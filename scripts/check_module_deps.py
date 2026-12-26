#!/usr/bin/env python3
"""Validate CoreEngine module manifests and optional #include boundary enforcement."""
from __future__ import annotations

import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path

# Committed manifest-only dependency map (requires edges); bumped when graph.json shape changes.
DEPENDENCY_GRAPH_SCHEMA_VERSION = 1
DEPENDENCY_GRAPH_REL = Path("docs/deps/graph.json")
DEPENDENCY_SUMMARY_REL = Path("docs/deps/SUMMARY.md")

# Layer labels align with docs/agentic/DEPENDENCY_POLICY.md (section "Layers").
_MODULE_LAYERS: dict[str, str] = {
    "core.math": "Foundation",
    "core.influence.types": "Foundation",
    "core.logging": "Foundation",
    "core.session": "Systems",
    "core.telemetry": "Systems",
    "core.interfaces": "Contracts",
    "core.ai": "Systems",
    "core.influence": "Systems",
    "core.collision": "Systems",
    "core.map": "Systems",
    "core.gameloop": "Systems",
    "core.combat": "Systems",
    "core.gamestate": "Integration",
    "core.serialization": "Integration",
    "core.ai_advanced": "Experimental",
}

_LAYER_ORDER = ("Foundation", "Contracts", "Systems", "Integration", "Experimental")

SEMVER_RE = re.compile(
    r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(-[0-9A-Za-z.-]+)?(\+[0-9A-Za-z.-]+)?$"
)
ID_RE = re.compile(r"^[a-z][a-z0-9]*(\.[a-z][a-z0-9_]*)+$")
INCLUDE_RE = re.compile(r'^\s*#\s*include\s+([<"])([^>"]+)[>"]', re.MULTILINE)
STANDALONE_TEST_TARGET_RE = re.compile(r"^coreengine_[a-z0-9_]+_tests$")
ADD_COREENGINE_OBJECT_LIB_RE = re.compile(
    r"add_library\s*\(\s*(coreengine_[a-z0-9_]+)\s+OBJECT\b",
    re.IGNORECASE,
)
CMAKE_LINK_SCOPE_KEYWORDS = frozenset({"PRIVATE", "PUBLIC", "INTERFACE"})
GENEXPR_COREENGINE_RE = re.compile(r"\$<[^:>]+:(coreengine_[a-z0-9_]+)>")
UNRESOLVED_CMAKE_VAR_RE = re.compile(r"\$\{")

# Phase 2: strict include boundaries. Other modules remain manifest-only until opted in.
INCLUDE_ENFORCED_MODULES = frozenset(
    {
        "core.math",
        "core.influence.types",
        "core.influence",
        "core.logging",
        "core.interfaces",
        "core.gameloop",
        "core.map",
        "core.ai",
        "core.serialization",
        "core.collision",
        "core.combat",
        "core.gamestate",
        "core.session",
        "core.telemetry",
    }
)


@dataclass
class CheckResult:
    errors: list[str]
    warnings: list[str]
    standalone_link_check_ran: bool = False

    @property
    def ok(self) -> bool:
        return not self.errors


def load_manifests(registry_path: Path, modules_dir: Path) -> tuple[list[str], dict, list[str]]:
    errors: list[str] = []
    registry = json.loads(registry_path.read_text())
    module_ids: list[str] = registry.get("modules", [])
    manifests: dict[str, dict] = {}

    for mid in module_ids:
        manifest_file = modules_dir / f"{mid}.module.json"
        if not manifest_file.is_file():
            errors.append(f"missing manifest for {mid}: {manifest_file}")
            continue
        data = json.loads(manifest_file.read_text())
        manifests[mid] = data

        if data.get("id") != mid:
            errors.append(f"{manifest_file}: id {data.get('id')!r} != registry entry {mid!r}")
        if not ID_RE.match(data.get("id", "")):
            errors.append(f"{manifest_file}: invalid id")
        if not SEMVER_RE.match(data.get("version", "")):
            errors.append(f"{manifest_file}: invalid version {data.get('version')!r}")
        path = data.get("path", "")
        repo_root = registry_path.parents[3]
        if not (repo_root / path).is_dir():
            errors.append(f"{manifest_file}: path not found: {path}")

        for dep in data.get("requires", {}):
            if dep not in module_ids:
                errors.append(f"{manifest_file}: requires unknown module {dep!r}")

    extra = {p.stem.replace(".module", "") for p in modules_dir.glob("*.module.json")}
    extra -= set(module_ids)
    if extra:
        errors.append(f"manifests not listed in registry: {sorted(extra)}")

    return module_ids, manifests, errors


def detect_requires_cycles(module_ids: list[str], manifests: dict) -> list[str]:
    errors: list[str] = []
    WHITE, GRAY, BLACK = 0, 1, 2
    color = {m: WHITE for m in module_ids}

    def dfs(node: str, stack: list[str]) -> None:
        color[node] = GRAY
        stack.append(node)
        req = manifests.get(node, {}).get("requires", {})
        for dep in req:
            if dep not in color:
                continue
            if color[dep] == GRAY:
                errors.append(f"cycle in requires graph involving {dep}")
                continue
            if color[dep] == WHITE:
                dfs(dep, stack)
        stack.pop()
        color[node] = BLACK

    for m in module_ids:
        if color[m] == WHITE:
            dfs(m, [])
    return errors


def module_layer(module_id: str) -> str:
    """Policy layer label from DEPENDENCY_POLICY.md, or Unlabeled for unknown ids."""
    return _MODULE_LAYERS.get(module_id, "Unlabeled")


def build_dependency_graph(
    module_ids: list[str],
    manifests: dict[str, dict],
    enforced_modules: frozenset[str],
) -> dict:
    """Deterministic manifest-only requires graph (sorted modules and edges)."""
    sorted_ids = sorted(module_ids)
    modules: list[dict] = []
    for mid in sorted_ids:
        data = manifests[mid]
        requires = data.get("requires", {}) or {}
        req_obj = {dep: requires[dep] for dep in sorted(requires.keys())}
        modules.append(
            {
                "id": mid,
                "version": data.get("version", ""),
                "path": data.get("path", ""),
                "requires": req_obj,
                "includeEnforced": mid in enforced_modules,
            }
        )
    edges: list[dict] = []
    for mid in sorted_ids:
        requires = manifests[mid].get("requires", {}) or {}
        for dep in sorted(requires.keys()):
            edges.append(
                {
                    "from": mid,
                    "to": dep,
                    "range": requires[dep],
                    "enforced": mid in enforced_modules,
                }
            )
    edges.sort(key=lambda e: (e["from"], e["to"]))
    return {
        "schemaVersion": DEPENDENCY_GRAPH_SCHEMA_VERSION,
        "modules": modules,
        "edges": edges,
    }


def render_dependency_graph_json(graph: dict) -> str:
    """Canonical JSON text for graph.json (trailing newline)."""
    return json.dumps(graph, indent=2, sort_keys=True, ensure_ascii=False) + "\n"


def render_dependency_summary_md(
    graph: dict,
    module_ids: list[str],
    manifests: dict[str, dict],
) -> str:
    """Human summary derived from the same structure as graph.json (deterministic)."""
    include_by_id = {m["id"]: m["includeEnforced"] for m in graph["modules"]}
    lines: list[str] = [
        "# Module dependency map (manifest `requires` only)",
        "",
        "Committed artifacts under `docs/deps/` are generated by "
        "`scripts/check_module_deps.py` from `docs/agentic/modules/registry.json` "
        "and each `*.module.json`. Regenerate by running the checker after manifest "
        "edits; do not hand-edit `graph.json` or `SUMMARY.md`.",
        "",
        "## Modules by policy layer",
        "",
    ]
    sorted_ids = sorted(module_ids)
    by_layer: dict[str, list[str]] = {}
    for layer in _LAYER_ORDER:
        by_layer[layer] = []
    by_layer["Unlabeled"] = []
    for mid in sorted_ids:
        layer = module_layer(mid)
        if layer not in by_layer:
            by_layer[layer] = []
        by_layer[layer].append(mid)
    extra_layers = sorted(k for k in by_layer if k not in _LAYER_ORDER and k != "Unlabeled")
    section_order = list(_LAYER_ORDER) + extra_layers + ["Unlabeled"]
    for layer in section_order:
        mods = sorted(by_layer.get(layer, []))
        if not mods:
            continue
        lines.append(f"### {layer}")
        lines.append("")
        for mid in mods:
            data = manifests[mid]
            req = data.get("requires", {}) or {}
            ie = "yes" if include_by_id[mid] else "no"
            req_bits = ", ".join(f"`{d}` {req[d]!r}" for d in sorted(req.keys()))
            if not req_bits:
                req_bits = "_(none)_"
            lines.append(
                f"- **{mid}** — `{data['path']}` v{data['version']} — "
                f"requires: {req_bits} — include enforcement: {ie}"
            )
        lines.append("")
    lines.extend(
        [
            "## Requires edges (manifest only)",
            "",
            "Sorted by `from`, then `to`.",
            "",
            "| from | to | range | from includes enforced |",
            "| --- | --- | --- | --- |",
        ]
    )
    for e in graph["edges"]:
        en = "yes" if e["enforced"] else "no"
        lines.append(f"| `{e['from']}` | `{e['to']}` | `{e['range']}` | {en} |")
    lines.append("")
    return "\n".join(lines) + "\n"


def verify_core_interfaces_changelog(repo_root: Path, manifests: dict[str, dict]) -> list[str]:
    """Ensure core/interfaces/CHANGELOG.md documents the manifest version for core.interfaces."""
    errors: list[str] = []
    mid = "core.interfaces"
    if mid not in manifests:
        return errors
    version = manifests[mid].get("version", "")
    if not version or not SEMVER_RE.match(version):
        return errors
    changelog_path = repo_root / "core" / "interfaces" / "CHANGELOG.md"
    if not changelog_path.is_file():
        errors.append(
            "core/interfaces/CHANGELOG.md: missing; add it when maintaining core.interfaces "
            "(semver section must match docs/agentic/modules/core.interfaces.module.json)"
        )
        return errors
    text = changelog_path.read_text(encoding="utf-8", errors="replace")
    heading = f"## [{version}]"
    if heading not in text:
        errors.append(
            f"core/interfaces/CHANGELOG.md: expected a line {heading!r} matching manifest version "
            f"{version!r}; append a changelog entry when bumping core.interfaces"
        )
    return errors


def verify_dependency_map_artifacts(
    repo_root: Path,
    module_ids: list[str],
    manifests: dict[str, dict],
    enforced_modules: frozenset[str],
) -> list[str]:
    """Return errors if committed graph.json / SUMMARY.md differ from the generator (bytes)."""
    errors: list[str] = []
    if len(module_ids) != len(manifests):
        return errors
    if any(mid not in manifests for mid in module_ids):
        return errors
    graph = build_dependency_graph(module_ids, manifests, enforced_modules)
    expected_json = render_dependency_graph_json(graph)
    expected_md = render_dependency_summary_md(graph, module_ids, manifests)

    graph_path = repo_root / DEPENDENCY_GRAPH_REL
    summary_path = repo_root / DEPENDENCY_SUMMARY_REL
    if not graph_path.is_file():
        errors.append(f"missing committed dependency map: {DEPENDENCY_GRAPH_REL}")
    else:
        actual = graph_path.read_bytes()
        if actual != expected_json.encode("utf-8"):
            errors.append(
                f"{DEPENDENCY_GRAPH_REL}: out of date or hand-edited; "
                f"regenerate from manifests (byte mismatch with generator output)"
            )
    if not summary_path.is_file():
        errors.append(f"missing committed dependency summary: {DEPENDENCY_SUMMARY_REL}")
    else:
        actual = summary_path.read_bytes()
        if actual != expected_md.encode("utf-8"):
            errors.append(
                f"{DEPENDENCY_SUMMARY_REL}: out of date or hand-edited; "
                f"regenerate from manifests (byte mismatch with generator output)"
            )
    return errors


def module_id_for_core_include(include_path: str, manifests: dict) -> str | None:
    if not include_path.startswith("core/"):
        return None
    best: tuple[int, str | None] = (0, None)
    for mid, data in manifests.items():
        mod_path = data.get("path", "").rstrip("/")
        if include_path == mod_path or include_path.startswith(mod_path + "/"):
            if len(mod_path) > best[0]:
                best = (len(mod_path), mid)
    return best[1]


def check_include_line(
    include_path: str,
    *,
    source_file: Path,
    repo_root: Path,
    module_id: str,
    module_root: Path,
    manifests: dict,
) -> str | None:
    """Return an error message if the include violates module boundaries, else None."""
    requires = manifests[module_id].get("requires", {})

    if include_path.startswith("core/"):
        target = module_id_for_core_include(include_path, manifests)
        if target is None:
            return f"unknown core include {include_path!r}"
        if target == module_id:
            return None
        if target not in requires:
            return (
                f"include {include_path!r} pulls in {target!r} "
                f"but manifest requires does not list it"
            )
        return None

    if include_path.startswith("platform/") or include_path.startswith("ffi/"):
        return f"illegal include {include_path!r} (core modules must not include platform/ffi)"

    resolved = (source_file.parent / include_path).resolve()
    try:
        resolved.relative_to(module_root.resolve())
        return None
    except ValueError:
        pass

    for req_id in requires:
        req_path = (repo_root / manifests[req_id].get("path", "")).resolve()
        if not req_path.is_dir():
            continue
        try:
            resolved.relative_to(req_path)
            return None
        except ValueError:
            continue

    return f"include {include_path!r} resolves outside {module_root.relative_to(repo_root)}"


def build_coreengine_lib_to_module_map(
    repo_root: Path,
    manifests: dict[str, dict],
) -> dict[str, str]:
    """Map ``coreengine_*`` OBJECT library target names to manifest module ids.

    Only targets declared via ``add_library(... OBJECT ...)`` in ``core/*/CMakeLists.txt``
    are included (e.g. header-only ``core.interfaces`` has no entry).
    """
    path_to_module: dict[str, str] = {}
    for mid, data in manifests.items():
        path = data.get("path", "")
        if path.startswith("core/"):
            path_to_module[path] = mid

    mapping: dict[str, str] = {}
    for cmake_path in sorted(repo_root.glob("core/*/CMakeLists.txt")):
        rel_dir = cmake_path.parent.relative_to(repo_root).as_posix()
        mid = path_to_module.get(rel_dir)
        if mid is None:
            continue
        text = cmake_path.read_text(encoding="utf-8", errors="replace")
        for match in ADD_COREENGINE_OBJECT_LIB_RE.finditer(text):
            mapping[match.group(1)] = mid
    return mapping


def module_id_from_standalone_test_target(test_target: str) -> str | None:
    """``coreengine_collision_tests`` → ``core.collision`` (same suffix rule as libraries)."""
    if not test_target.startswith("coreengine_") or not test_target.endswith("_tests"):
        return None
    suffix = test_target.removeprefix("coreengine_").removesuffix("_tests")
    if not suffix:
        return None
    return "core." + suffix.replace("_", ".")


def transitive_require_closure(module_id: str, manifests: dict[str, dict]) -> set[str]:
    """Module id plus all manifest ``requires`` descendants (transitive)."""
    closure: set[str] = set()
    stack = [module_id]
    while stack:
        mid = stack.pop()
        if mid in closure:
            continue
        closure.add(mid)
        for dep in (manifests.get(mid, {}).get("requires") or {}):
            stack.append(dep)
    return closure


def _strip_cmake_comments(text: str) -> str:
    out: list[str] = []
    for line in text.splitlines():
        out.append(re.sub(r"#.*", "", line))
    return "\n".join(out)


def _cmake_unquote(token: str) -> str:
    if len(token) >= 2 and token[0] == token[-1] and token[0] in "\"'":
        return token[1:-1]
    return token


def _tokenize_target_link_body(body: str) -> tuple[list[str], list[str]]:
    """Return (coreengine libs, errors) from a target_link_libraries argument list."""
    errors: list[str] = []
    cleaned = _strip_cmake_comments(body)
    # Unwrap common generator expressions that embed object-library targets.
    cleaned = GENEXPR_COREENGINE_RE.sub(r"\1", cleaned)
    raw_tokens = re.split(r"[\s,]+", cleaned)
    libs: list[str] = []
    for raw in raw_tokens:
        token = raw.strip()
        if not token:
            continue
        token = _cmake_unquote(token)
        if token in CMAKE_LINK_SCOPE_KEYWORDS:
            continue
        if token.startswith("GTest::") or token == "GTest::gtest_main":
            continue
        if UNRESOLVED_CMAKE_VAR_RE.search(token):
            errors.append(
                "standalone link check: unresolved CMake variable in target_link_libraries "
                f"({token!r}); list coreengine_* object libraries explicitly instead of ${'{'}VAR{'}'} "
                "or generator expressions the checker cannot expand"
            )
            continue
        if token.startswith("$<"):
            errors.append(
                "standalone link check: unresolved generator expression in target_link_libraries "
                f"({token!r}); list coreengine_* object libraries explicitly"
            )
            continue
        if token.startswith("coreengine_"):
            libs.append(token)
    return libs, errors


def _extract_target_link_calls(cmake_text: str) -> list[tuple[str, str]]:
    """Find target_link_libraries( coreengine_*_tests ... ) and return (target, inner args)."""
    calls: list[tuple[str, str]] = []
    needle = "target_link_libraries"
    pos = 0
    while pos < len(cmake_text):
        idx = cmake_text.find(needle, pos)
        if idx < 0:
            break
        pos = idx + len(needle)
        while pos < len(cmake_text) and cmake_text[pos].isspace():
            pos += 1
        if pos >= len(cmake_text) or cmake_text[pos] != "(":
            continue
        depth = 0
        start = pos
        i = pos
        while i < len(cmake_text):
            ch = cmake_text[i]
            if ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
                if depth == 0:
                    inner = cmake_text[start + 1 : i]
                    parts = inner.split(None, 1)
                    if parts:
                        target = parts[0].strip()
                        body = parts[1] if len(parts) > 1 else ""
                        if STANDALONE_TEST_TARGET_RE.match(target):
                            calls.append((target, body))
                    pos = i + 1
                    break
            i += 1
        else:
            break
    return calls


def parse_standalone_test_link_libraries(cmake_text: str) -> tuple[dict[str, list[str]], list[str]]:
    """Extract ``coreengine_*`` link items for standalone ``coreengine_*_tests`` executables."""
    links: dict[str, set[str]] = {}
    errors: list[str] = []
    for target, body in _extract_target_link_calls(cmake_text):
        libs, tok_errors = _tokenize_target_link_body(body)
        errors.extend(tok_errors)
        if target not in links:
            links[target] = set()
        links[target].update(libs)
    return {t: sorted(v) for t, v in links.items()}, errors


def check_standalone_test_link_libraries(
    repo_root: Path,
    manifests: dict[str, dict],
    *,
    cmake_path: Path | None = None,
    require_top_level_cmake: bool = False,
) -> tuple[list[str], bool]:
    """Fail when a COREENGINE_*_STANDALONE test executable links outside allowed object libs.

    Returns (errors, ran). When the default top-level ``CMakeLists.txt`` is missing and
    ``require_top_level_cmake`` is true, returns a failure and ``ran=False``. Fixture trees
    may omit the check by passing ``cmake_path`` or setting ``require_top_level_cmake`` false
    only when not using the real repo root.
    """
    cmake_file = cmake_path if cmake_path is not None else repo_root / "CMakeLists.txt"
    if not cmake_file.is_file():
        if cmake_path is None and require_top_level_cmake:
            return (
                [
                    "standalone link check: missing top-level CMakeLists.txt "
                    f"at {cmake_file}; "
                    "cannot validate COREENGINE_*_STANDALONE target_link_libraries"
                ],
                False,
            )
        return [], False

    lib_to_module = build_coreengine_lib_to_module_map(repo_root, manifests)
    test_links, parse_errors = parse_standalone_test_link_libraries(
        cmake_file.read_text(encoding="utf-8", errors="replace")
    )
    errors: list[str] = list(parse_errors)

    for test_target, linked_libs in sorted(test_links.items()):
        owner = module_id_from_standalone_test_target(test_target)
        if owner is None:
            errors.append(f"standalone link check: unrecognized test target name {test_target!r}")
            continue
        if owner not in manifests:
            errors.append(
                f"standalone link check: test target {test_target!r} maps to unknown module {owner!r}"
            )
            continue

        allowed_modules = transitive_require_closure(owner, manifests)
        for lib in linked_libs:
            dep_module = lib_to_module.get(lib)
            if dep_module is None:
                errors.append(
                    f"{test_target}: links unknown or non-module library {lib!r} "
                    f"(expected coreengine_* OBJECT libraries declared in core/*/CMakeLists.txt)"
                )
                continue
            if dep_module not in allowed_modules:
                allowed_sorted = ", ".join(sorted(allowed_modules))
                errors.append(
                    f"{test_target}: illegal link to {lib!r} ({dep_module!r}); "
                    f"standalone {owner!r} may only link object libraries for {owner!r} "
                    f"and its manifest requires closure: {allowed_sorted}"
                )
    return errors, True


def check_include_boundaries(
    repo_root: Path,
    module_ids: list[str],
    manifests: dict,
    enforced: frozenset[str] = INCLUDE_ENFORCED_MODULES,
) -> list[str]:
    errors: list[str] = []
    for mid in module_ids:
        if mid not in enforced:
            continue
        mod_path = manifests[mid].get("path", "")
        module_root = repo_root / mod_path
        if not module_root.is_dir():
            continue
        for source in sorted(module_root.rglob("*")):
            if source.suffix not in {".h", ".hpp", ".cpp", ".cc"}:
                continue
            text = source.read_text(encoding="utf-8", errors="replace")
            for match in INCLUDE_RE.finditer(text):
                include_path = match.group(2)
                err = check_include_line(
                    include_path,
                    source_file=source,
                    repo_root=repo_root,
                    module_id=mid,
                    module_root=module_root,
                    manifests=manifests,
                )
                if err:
                    rel = source.relative_to(repo_root)
                    errors.append(f"{mid}: {rel}: {err}")
    return errors


def run_checks(
    repo_root: Path,
    *,
    enforced_modules: frozenset[str] | None = None,
    skip_standalone_link_check: bool = False,
) -> CheckResult:
    registry_path = repo_root / "docs/agentic/modules/registry.json"
    modules_dir = repo_root / "docs/agentic/modules"
    errors: list[str] = []
    warnings: list[str] = []

    module_ids, manifests, manifest_errors = load_manifests(registry_path, modules_dir)
    errors.extend(manifest_errors)
    errors.extend(detect_requires_cycles(module_ids, manifests))

    enforced = enforced_modules if enforced_modules is not None else INCLUDE_ENFORCED_MODULES
    # Drift gate: committed docs/deps/* must match manifest-only generator output (byte-for-byte).
    if not manifest_errors and len(module_ids) == len(manifests) and all(
        m in manifests for m in module_ids
    ):
        errors.extend(verify_dependency_map_artifacts(repo_root, module_ids, manifests, enforced))

    errors.extend(verify_core_interfaces_changelog(repo_root, manifests))

    errors.extend(check_include_boundaries(repo_root, module_ids, manifests, enforced))

    standalone_link_check_ran = False
    if not skip_standalone_link_check and not manifest_errors and manifests:
        link_errors, standalone_link_check_ran = check_standalone_test_link_libraries(
            repo_root,
            manifests,
            require_top_level_cmake=True,
        )
        errors.extend(link_errors)

    skipped = set(module_ids) - set(enforced)
    if skipped:
        warnings.append(
            "include-path enforcement skipped for: "
            + ", ".join(sorted(skipped))
            + " (manifest validation only)"
        )

    return CheckResult(
        errors=errors,
        warnings=warnings,
        standalone_link_check_ran=standalone_link_check_ran,
    )


def main(argv: list[str] | None = None) -> int:
    repo_root = Path(__file__).resolve().parents[1]
    result = run_checks(repo_root)
    for w in result.warnings:
        print(f"NOTE: {w}")
    if not result.ok:
        print("FAIL:")
        for e in result.errors:
            print(f"  - {e}")
        return 1
    n = len(json.loads((repo_root / "docs/agentic/modules/registry.json").read_text())["modules"])
    enforced = ", ".join(sorted(INCLUDE_ENFORCED_MODULES))
    print(f"OK: {n} module manifests validated.")
    print(f"OK: dependency map matches committed {DEPENDENCY_GRAPH_REL} and {DEPENDENCY_SUMMARY_REL}.")
    print(f"OK: include boundaries enforced for: {enforced}")
    if result.standalone_link_check_ran:
        print("OK: COREENGINE_*_STANDALONE test link libraries match manifest requires closure.")
    return 0


if __name__ == "__main__":
    sys.exit(main())