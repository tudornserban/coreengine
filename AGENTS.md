# CoreEngine — agent instructions

IDE-agnostic operating instructions for all AI agents (Antigravity, Claude Code, Codex, Cursor, Windsurf, CLI runners).

This repository uses an **additive, module-by-module** workflow powered by the shared V2 workflow engine (`AgentWorkflowAdaptations`) and configured in [`workflow/project.yaml`](workflow/project.yaml). Phase 1 scaffold lives under `docs/agentic/`.

## Personal memory (MCP server "memory")

You have access to Tudor's personal memory through the `memory` MCP server. Use it like this:

1. At the start of each new task or conversation, call `memory_core` once and follow any instructions it returns. They are Tudor's standing preferences.
2. Before making a choice that depends on Tudor's preferences, setup, projects, tools, or past decisions, call `memory_search` with a short natural-language query. Use `memory_get` for a specific fact ID.
3. When you learn something durable about Tudor that would still be true in a month (a preference, an instruction, a decision, a tool or project fact), call `memory_propose` with:
   - one atomic statement in English, in the third person ("Tudor prefers ..."), under 280 characters
   - the right `store`, `kind`, `scope`, `topic` and, when it replaces something, a `slot` or `target_fact_id` with `action: "update"`
   - `confidence`: 0.9+ if Tudor said it explicitly, 0.6–0.8 if strongly implied, below 0.6 if it's a guess
   - `evidence`: a short quote or a description of where it came from
4. Don't propose temporary task details, secrets, tokens, passwords, or anything about other people's health.
5. If Tudor corrects a remembered fact, propose an update or a retraction that points to the old fact's ID.
6. Never claim something was remembered until `memory_propose` returns a proposal ID. The curator merges proposals later.

## Shared V2 Workflow Engine (Library / Module Mode)

This repository uses `project_type: library` with `module_workflow.enabled: true` configured in [`workflow/project.yaml`](workflow/project.yaml) and powered by `AgentWorkflowAdaptations`. GitHub (`origin`, `gh_cli`) is the canonical single source of truth.

- Validate project configuration and workflow wiring:
  `python3 scripts/workflow.py check-project`
- Always initialize module tasks with `--module <module_id>` (or `--cross-cutting` for approved multi-module changes):
  `python3 scripts/workflow.py state init <feature_id> --module <module_id>`
- Validate workflow state and handoffs:
  `python3 scripts/workflow.py validate`
- Dry-run state machine and check Git/PR preconditions:
  `python3 scripts/workflow.py state dry-run`
  `python3 scripts/workflow.py git-mr check`
- Honor `GIT_ENABLED` before any mutating Git command; never fabricate telemetry or self-approve reviews.

## Scope rules

1. **One module per task** unless the user explicitly asks for cross-cutting work (`--cross-cutting`).
2. **Path allowlists** — when editing module `core.<name>`, you may read/write:
   - `docs/agentic/modules/core.<name>.module.json`
   - Paths under that module’s `path` in the manifest (see [INVENTORY.md](docs/agentic/INVENTORY.md))
   - Matching tests under `tests/UnitTests/` or `tests/IntegrationTests/` for that area
   - Shared docs: `docs/agentic/*`, `docs/ARCHITECTURE.md` (if behavior changed)
3. **Do not read other modules’ implementation** for context when working a single module — use `core/interfaces` headers and the target module only. Exception: integration modules (`core.gamestate`, `core.serialization`) when the task requires it.
4. **No platform or FFI changes** when working `core/*` unless the task is platform/FFI scoped.
5. **No wide refactors** in inventory/scaffold PRs — extract interfaces in dedicated Phase 2+ PRs.

## Module metadata

- Manifest schema: [docs/agentic/manifest.schema.json](docs/agentic/manifest.schema.json)
- Registry: [docs/agentic/modules/registry.json](docs/agentic/modules/registry.json)
- Per-module semver: `version` field in each `*.module.json`

### Version bump rules

| Change | Bump |
|--------|------|
| Internal-only, no export/API change | Patch |
| New export or backward-compatible behavior | Minor |
| Remove/rename export or break callers | Major |

Update the module’s `*.module.json` in the same PR as the code change.

For **`core.interfaces`** (headers under `core/interfaces/`), treat the manifest **`exports`** list as the published API surface — the same table applies (add/remove/rename an export, or break implementers or callers, drives minor vs major; doc-only or internal manifest tweaks with no contract change can be patch). **Every** manifest version bump for `core.interfaces` must append an entry under the matching `## [version]` heading in [`core/interfaces/CHANGELOG.md`](core/interfaces/CHANGELOG.md). Do not bump the module version in a PR without updating that changelog; `./scripts/check-module-deps.sh` (via `scripts/check_module_deps.py`) **fails** if `core/interfaces/CHANGELOG.md` lacks a `## [version]` heading matching the manifest. If you add a new published interface package later, add a semver-keyed changelog beside it and wire the same rule in docs.

Manifest `requires` entries store SemVer **ranges** (e.g. `^1.0.0`), but the checker does **not** verify that a dependency's published `version` satisfies those ranges—it only checks graph shape, cycles, `#include` boundaries, and (for standalones) link closure. Patch/minor/major bump rules are a **human/agent convention**, not enforced in code.

## Verification

Full-engine gate (GitLab `build-and-test` job). Run from the **repository root**:

```bash
export CXX="${CXX:-g++}"
cmake -S . -B build -G Ninja -DBUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./scripts/check-module-deps.sh
python3 scripts/test_check_module_deps.py
./scripts/run-math-module-tests.sh
./scripts/run-influence-module-tests.sh
./scripts/run-influence-types-module-tests.sh
./scripts/run-logging-module-tests.sh
./scripts/run-interfaces-module-tests.sh
./scripts/run-gameloop-module-tests.sh
./scripts/run-map-module-tests.sh
./scripts/run-ai-module-tests.sh
./scripts/run-serialization-module-tests.sh
./scripts/run-collision-module-tests.sh
./scripts/run-combat-module-tests.sh
./scripts/run-session-module-tests.sh
./scripts/run-telemetry-module-tests.sh
./scripts/check_docs_links.py
python3 scripts/test_check_docs_links.py
```

Optional (not in `.gitlab-ci.yml`): `./scripts/verify-ffi-build.sh`

GitLab CI runs `check-module-deps.sh`, full `ctest` in `build-and-test`, and standalone runners for **math**, **influence**, and **logging** only — see [docs/agentic/BUILD_INTEGRATION.md](docs/agentic/BUILD_INTEGRATION.md).

**Include enforcement:** `./scripts/check-module-deps.sh` enforces `#include` boundaries for opted-in registry modules (see `INCLUDE_ENFORCED_MODULES` in `scripts/check_module_deps.py`), including `core.gameloop` as of Phase 3 A3.2, `core.map` as of Phase 3 A3.3, `core.ai` as of Phase 3 A3.4, `core.serialization` as of Phase 3 A3.5, `core.collision` as of R1.3 (A3.6), `core.combat` as of R1.6, `core.gamestate` as of R2.1, `core.session` (lobby, offline resolution, online lockstep), and `core.telemetry` (headless trace, digest, determinism fuzz, offline batch).

See [docs/agentic/BUILD_INTEGRATION.md](docs/agentic/BUILD_INTEGRATION.md).

## Phase 2 pilot

**`core.math`** — see [core/math/MODULE.md](core/math/MODULE.md) and [docs/agentic/PHASE2_PILOT.md](docs/agentic/PHASE2_PILOT.md).

Math-only verification:

```bash
./scripts/run-math-module-tests.sh
```

Influence-only verification:

```bash
./scripts/run-influence-module-tests.sh
```

Gameloop-only verification:

```bash
./scripts/run-gameloop-module-tests.sh
```

## Human docs

- [Architecture](docs/ARCHITECTURE.md)
- [Coding guidelines](docs/CODING_GUIDELINES.md)
- [Agentic index](docs/agentic/README.md)