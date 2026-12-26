# Module: `core.telemetry`

Manifest: [docs/agentic/modules/core.telemetry.module.json](../../docs/agentic/modules/core.telemetry.module.json)

## Purpose

Platform-agnostic headless playtesting. The module records an opt-in tick trace, builds a compact `MatchDigest`, re-simulates `IDeterministicMatch` episodes to check rollback hashes, and runs seeded batches through `PlayMode::OfflineResolution`.

It does not own lobby sockets, `RTSGameState`, or `BotPlayer::TrySpawn`. `BuildOfflinePlan` copies the six `Genome` weights into `DecisionPlan` commands and draws every random value from `DeterministicRNG`. Digest JSON is a separate document. It is not written into `CaptureCanonicalState`.

The flat C entry points (`ce_batch_run`, `ce_batch_run_match`, `ce_match_digest_json`, `ce_determinism_verify`) live in `ffi/` so a Python runner can call them without C++ types on the ABI. `core/interfaces/` is unchanged. That FFI surface is the cross-cutting part of this module.

## Public surface (`exports`)

```cpp
#include "core/telemetry/TelemetrySink.h"
#include "core/telemetry/MatchDigest.h"
#include "core/telemetry/DeterminismVerifier.h"
#include "core/telemetry/BatchMatchRunner.h"
#include "core/telemetry/ReferenceMatch.h"
#include "core/telemetry/GenomePolicy.h"
```

| Symbol | Header |
|--------|--------|
| `TraceEvent`, `TraceEventKind` | `TraceEvent.h` |
| `EventTraceBuffer` | `EventTraceBuffer.h` |
| `TelemetrySink`, `ITelemetryHost` | `TelemetrySink.h` |
| `MatchDigest`, `TurningPoint` | `MatchDigest.h` |
| `InvariantView`, `IInvariantSource`, `DeterminismReport`, `VerifyDeterminism` | `DeterminismVerifier.h` |
| `GenomeWeights`, `BotPolicy`, `BuildOfflinePlan` | `GenomePolicy.h` |
| `BatchConfig`, `BatchReport`, `RunBatch` | `BatchMatchRunner.h` |
| `ReferenceMatch` | `ReferenceMatch.h` |

`TelemetrySink` starts disabled. `Record`, `ObserveLeader`, `ObserveTick`, and `SetMetric` return before touching the ring while disabled.

## Dependencies (`requires`)

| Module | Range | Why |
|--------|-------|-----|
| `core.math` | `^1.1.0` | `DeterministicRNG` for plans and the reference match |
| `core.session` | `^1.1.0` | `IDeterministicMatch`, `ResolveOffline`, `PlayMode::OfflineResolution` |

## Invariants

- No platform, SDL, Raylib, Unreal, or OS headers.
- Disabled capture does not append events or metrics.
- `MatchDigest::ToJson` is not part of a canonical snapshot.
- Fuzz and bot draws go through `DeterministicRNG`. `Genome::Random` (`std::rand`) is not used.
- `VerifyDeterminism` restores checkpoints and requires the resimulated hash sequence to match the first run.
- Kinematics must be finite. Territory shares, when the sampler provides them, must sum to the expected total.
- `RunBatch` resolves every episode with `ResolveOffline`.

## Tests

```bash
./scripts/run-telemetry-module-tests.sh
```

| File | Role |
|------|------|
| `tests/UnitTests/Telemetry/TelemetryModuleTest.cpp` | Ring, digest, plans, rollback, batch report |
| `tests/UnitTests/Telemetry/TelemetryHeaderCompileTest.cpp` | Public headers |
| `tests/IntegrationTests/TelemetryPlaytestTest.cpp` | Canonical isolation, null platform, C API, vtable |

Full engine gate (includes the integration file and `ffi/c_api.cpp`):

```bash
cmake -S . -B build -G Ninja -DBUILD_TESTS=ON -DBUILD_FFI=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Python: `ffi/python/playtest.py` (`Playtest.open`, `run_batch`, `Engine.digest`, `Engine.verify`, `MatchCallbacks`).

## Change checklist

- [ ] Bump manifest version if exports change
- [ ] `./scripts/check-module-deps.sh`
- [ ] `./scripts/run-telemetry-module-tests.sh`
- [ ] Full `ctest` when `ffi/` or session call shape changes
