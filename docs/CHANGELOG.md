# CoreEngine Changelog

This document tracks changes made to CoreEngine, including those driven by game-seed integration feedback.  
Each entry links back to the originating proposal document where applicable.

---

## 2026-12-27 — WebAssembly JSON host bridge & Godot 4 `coreengine_web_bridge` addon

- Added header-only C++17 WebAssembly JSON host ABI in [`platform/web/CoreEngineWebHost.h`](../platform/web/CoreEngineWebHost.h) (`COREENGINE_REGISTER_JSON_WEB_HOST` and `COREENGINE_REGISTER_WEB_HOST_FUNCS`, exception-safe JSON error escaping, zero `core/*` or OS headers).
- Added reusable CMake helper [`cmake/CoreEngineWebHost.cmake`](../cmake/CoreEngineWebHost.cmake) (`coreengine_add_web_host()`) configuring single-threaded Emscripten WASM targets (no `SharedArrayBuffer` / COOP / COEP headers) and cleanly no-oping on non-Emscripten desktop builds.
- Added zero-dependency browser/Node JS loader [`platform/web/coreengine_web_host_loader.js`](../platform/web/coreengine_web_host_loader.js) and Godot 4 HTML5 bridge addon under `platform/godot/addons/coreengine_web_bridge/` (`CoreWebHostBridge` using `JavaScriptBridge.get_interface()`, zero `JavaScriptBridge.eval()`, mockable for headless desktop tests).
- Added standalone automated test suites: `platform/web/tests/test_web_host_abi.cpp`, `platform/web/tests/test_loader.mjs`, and `platform/godot/tests/web_bridge_test.gd`.
- Updated [`platform/web/README.md`](../platform/web/README.md), [GODOT_INTEGRATION_GUIDE.md](GODOT_INTEGRATION_GUIDE.md), [GAME_SEEDS_INTEGRATION.md](GAME_SEEDS_INTEGRATION.md), and `README.md`.

---

## 2026-12-26 — Godot 4 platform adapter: `coreengine_tooltips` addon

- Added reusable Godot 4 contextual tooltips addon under `platform/godot/addons/coreengine_tooltips/` (`TooltipManager.gd`, `plugin.cfg`, `plugin.gd`, `README.md`) with `400 ms` hover delay, `50 ms` sibling transfer within a `200 ms` grace window, click-through `CanvasLayer`, viewport clamping, JSON catalog + `validate_catalog()` CI linter, default-ON Settings persistence, and injectable `StyleBox` theming.
- Added standalone headless Godot test suite at `platform/godot/tests/tooltip_core_test.gd`.
- Added [GODOT_INTEGRATION_GUIDE.md](GODOT_INTEGRATION_GUIDE.md) and linked it from `README.md` and [GAME_SEEDS_INTEGRATION.md](GAME_SEEDS_INTEGRATION.md).

---

## 2026-12-10 — Headless telemetry, digest, and determinism batch

- New `core.telemetry` module: opt-in `TelemetrySink` / `EventTraceBuffer`, `MatchDigest` JSON, `VerifyDeterminism`, and `RunBatch` for `PlayMode::OfflineResolution`.
- Digest and trace stay outside `CaptureCanonicalState`. Plan and reference-match randomness uses `DeterministicRNG`.
- FFI **1.5.0**: `ce_telemetry_set_enabled`, `ce_telemetry_set_metric`, `ce_match_digest_json`, `ce_determinism_verify`, `ce_batch_run`, `ce_batch_run_match`.
- Python helper: `ffi/python/playtest.py`.

---

## 2026-11-18 — macOS, Windows, and Android host builds

- CMake detects `COREENGINE_TARGET_PLATFORM` (`linux`, `macos`, `windows`, `android`, plus the existing Emscripten recipe).
- `./scripts/build-host-platform.sh` builds the static engine and `coreengine_ffi` for those targets. Toolchains: `cmake/toolchains/macos.cmake` (osxcross), `windows-mingw.cmake`, `android.cmake` (NDK r25+).
- Windows DLLs export the C API. Android shared libraries are 16 KB aligned and default to `c++_shared`. Android rejects GoogleTest, standalone module runners, and the SDL2 viewer.
- `platform/host/HostPlatform.h` is the compile-time OS name. `coreengine_host_check` fails the build if it disagrees with CMake. `core/` still does not include `platform/`.
- GitLab jobs `windows-mingw-ffi` and `android-arm64-ffi`. Details: [HOST_PLATFORMS.md](HOST_PLATFORMS.md).

---

## 2026-11-17 — Module includes follow the CoreEngine project root

- `core/*/CMakeLists.txt` publish `${PROJECT_SOURCE_DIR}` instead of `${CMAKE_SOURCE_DIR}`.
- A parent game can `add_subdirectory` CoreEngine and compile the `coreengine_*` object libraries without an extra `-I` for the CoreEngine root.

---

## 2026-11-17 — Shared RTS systems and dual-mode combat

- `ArenaGeometry` toroidal and clamped arena math in `core.math`.
- `IInfluenceEmitter` and `IUnitCombat` optional unit capabilities. `RTSUnit` implements both.
- `DeploymentTimer` accepts an initial charge fraction and `GrantCharge()`. `MultiTeamMatchState` covers FFA hold and time-limit wins. `ThinkTimer` already matched DynamicGO.
- `Obstacle` is the shared disc used by `MapObstacleComponent` and `PlacementValidator`.
- `ClusterDetector`, `EncirclementChecker`, `SurroundChecker`, and `TerritoryCalculator::UpdateGrid` cover clusters, liberties, surround samples, and N-team timed capture.
- `CombatManager` resolves influence attrition, direct attacks, and hybrid combat simultaneously.
- `TacticalFrontline` is a built-in steering behavior.

---

## 2026-03-25 — F1.5: platform adapter CMake options fail at configure

### F1.5 — `BUILD_SDL2` / `BUILD_RAYLIB` explicit stub failure

- `BUILD_SDL2=ON` and `BUILD_RAYLIB=ON` now abort CMake configure **before** `find_package`, with a clear `header-only stub` message.
- `COREENGINE_BUILD_SDL2_VIEWER` unchanged; see [VIEWER.md](VIEWER.md).
- Automated check: `scripts/test_check_platform_stub_options.py` (also run from `check-module-deps.sh`).

---

## 2026-03-25 — FFI 1.4.0 / core.gameloop 1.1.0: match end and territory fraction

### F1.4 — `MatchState::Advance`, snapshot winner/matchOver

- `MatchState::Advance` implements dominance hold (≥75% for 10 s) and 300 s timeout with draw on ties.
- `GameLogicEngine` honors `shouldEndCallback` in the normal fixed-step loop.
- FFI wires territory fractions into `MatchState`; `ce_snapshot_get` fills `winner` (`0`/`1`/`2`/`3`) and `matchOver`; `ce_engine_update` returns `0` after match end; `ce_territory_get_pct` returns a fraction in `[0, 1]`.
- `core.gameloop` manifest **1.1.0**; `CE_FFI_VERSION` **1.4.0**.

---

## 2026-03-25 — FFI 1.3.0 / core.gamestate 1.3.0: behavior acceleration registration

### F1.2 — `ce_behavior_register_accel` and hub acceleration path

- `ce_behavior_register_accel` registers a C callback as a direct-acceleration behavior (`CE_AccelFn` + optional `userdata`).
- `ce_behavior_register(const char*)` documented as deprecated no-op (symbol retained for ABI).
- `RTSGameState::Update` applies `CalculateAcceleration` when `GenerateFieldItems` is empty, then adds static field forces (map edges).
- `core.gamestate` manifest **1.3.0**; `CE_FFI_VERSION` **1.3.0**.

---

## 2026-03-25 — FFI 1.2.0: reset keeps RNG seed

### F1.3 — `ce_engine_reset` preserves create seed

- `EngineContext` stores the `rngSeed` from `ce_engine_create`; reset rebuilds `RTSGameState` with that seed instead of defaulting to 0.
- New `ce_engine_get_seed` reads the live `DeterministicRNG` seed (null engine → `0`).
- `CE_FFI_VERSION` bumped to **1.2.0**; bindings and docs updated.

---

## 2026-03-14 — RationalInsanity Bootstrap Sprint

Source: `GameSeeds/RationalInsanity/docs/strategic/engine-proposals.md`

### EP-001: VenusWars → CoreEngine Migration Cleanup ✅ (bootstrap)

**Files changed:** `RTSGameState.h/.cpp`, `RTSUnit.h/.cpp`, `CombatManager.h/.cpp`, `PlacementValidator.h/.cpp`, `MapObstacleComponent.h`, `DeploymentTimer.cpp`, `ThinkTimer.cpp`

Fixes applied during the RationalInsanity bootstrap to make CoreEngine compile cleanly:

- `RTSGameState` fully migrated from `PotentialFieldItem` to `InfluenceFieldItem`
- `RTSUnit` rewritten: removed `PotentialFieldController` / `PFCParameters` dependency (superseded by `InfluenceField::CalculateTotalForce()` in `RTSGameState::Update()`)
- `CombatManager` and `PlacementValidator` stubbed — game-specific logic belongs in the game layer
- `DeploymentTimer.cpp` and `ThinkTimer.cpp` syntax errors (missing closing braces) corrected
- `MapObstacleComponent` updated from `PotentialFieldItem` to `InfluenceFieldItem`

---

### EP-003: `RTSGameState` Perception Radius Setter/Getter ✅

**File changed:** `core/gamestate/RTSGameState.h`

`perceptionRadius_` was hardcoded at 300.0f in the constructor with no public accessor. Added:

```cpp
void SetPerceptionRadius(float radius) { perceptionRadius_ = radius; }
float GetPerceptionRadius() const { return perceptionRadius_; }
```

This is a safe, non-breaking additive change. Required before Epic 008 (per-construct perception tuning).

---

### EP-004: `StateMachine::AddState()` Duplicate Guard ✅

**File changed:** `GameSeeds/RationalInsanity/src/ConstructUnit.cpp`

`StateMachine::AddState()` already silently overwrites duplicate keys via `states_[name] = std::move(behavior)`. The game-layer guard in `ConstructUnit::SwapDust()` that manually checked `GetStates().find(key)` before calling `AddState()` was a leaky abstraction compensating for a non-existent problem.

Removed the redundant guard. `SwapDust()` now unconditionally calls `AddState()` then `SetState()`.

---

## Resolved Without Changes

| Proposal | Resolution |
|----------|-----------|
| EP-002: `BehaviorFactory::IsRegistered()` | Already present in `BehaviorFactory.h` — no action needed |
| EP-005: `RTSUnit::GetStateMachine()` const correctness | Already correctly exposed both const and non-const overloads — no action needed |
