# Module dependency policy (draft)

Enforcement is **active** for `core.math`, `core.influence.types`, `core.influence`, `core.logging`, `core.interfaces`, `core.gameloop`, `core.map`, `core.ai`, `core.serialization`, `core.collision`, `core.combat`, `core.gamestate`, `core.session`, and `core.telemetry` (`scripts/check-module-deps.sh`). **`core.ai_advanced`** remains manifest-only until opted in. **`requires` graphs must be acyclic** — no checker exceptions. Standalone `COREENGINE_*_STANDALONE` test executables in the top-level `CMakeLists.txt` may only link `coreengine_*` object libraries for that module and the transitive closure of its manifest `requires` (header-only `core.interfaces` has no object target). The link checker tokenises each `target_link_libraries` call literally: `${...}` variables and unexpanded generator expressions fail the check—list required `coreengine_*` libraries explicitly in CMake.

The committed manifest-only **`requires` graph** (machine-readable JSON plus a human summary) lives under [`docs/deps/`](../deps/). `scripts/check_module_deps.py` regenerates and byte-compares these files on every run so committed artifacts cannot drift from the manifests.

## Layers

1. **Foundation:** `core.math`, `core.influence.types`, `core.logging`
2. **Contracts:** `core.interfaces` (may depend on foundation / value-type leaves — not on `core.influence` systems)
3. **Systems:** `core.ai`, `core.influence`, `core.collision`, `core.map`, `core.gameloop`, `core.combat`, `core.session`, `core.telemetry`
4. **Integration:** `core.gamestate`, `core.serialization`
5. **Experimental:** `core.ai_advanced`

## Rules (target)

| Rule | Rationale |
|------|-----------|
| No `#include` from `core/` to `platform/` or `ffi/` | Platform-agnostic core |
| Systems must not `#include` concrete types from `core.gamestate/` except integration modules | Keeps agents scoped to one module |
| `core.collision` depends on `IGameUnit` and `IUnitKinematics`; includes enforced since R1.3; standalone tests construct `KinematicMockGameUnit` as of R3.1 | Interface-only dependency on game units |
| Depend only on modules listed in manifest `requires` | Checker validates presence and acyclic graph; **does not** verify that dependency `version` satisfies the stored range string |
| No cycles in `requires` | Enables ordered extraction; strictly enforced |

## Version bumps

See [AGENTS.md](../../AGENTS.md) — patch/minor/major rules apply per module `version` in `docs/agentic/modules/*.module.json`.