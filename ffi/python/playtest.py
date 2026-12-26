"""Headless playtest helper for AgenticWorkflow.

Drives CoreEngine through libcoreengine_ffi: batch OfflineResolution matches,
live-engine telemetry, MatchDigest JSON, and determinism checks. A MatchCallbacks
subclass is the flat stand-in for any IDeterministicMatch.
"""

from __future__ import annotations

import ctypes
import json
from pathlib import Path
from typing import Optional, Sequence


def _library_names() -> list[str]:
    return ["libcoreengine_ffi.so", "libcoreengine_ffi.dylib", "coreengine_ffi.dll"]


def find_library(explicit: Optional[str] = None) -> Path:
    if explicit:
        path = Path(explicit)
        if not path.is_file():
            raise FileNotFoundError(path)
        return path
    roots = [Path.cwd(), Path(__file__).resolve().parents[2] / "build"]
    for root in roots:
        for name in _library_names():
            candidate = root / name
            if candidate.is_file():
                return candidate
    raise FileNotFoundError("libcoreengine_ffi not found; pass the shared library path")


class CE_BatchConfig(ctypes.Structure):
    _fields_ = [
        ("matchCount", ctypes.c_uint32),
        ("baseSeed", ctypes.c_uint64),
        ("topK", ctypes.c_uint32),
        ("snapshotInterval", ctypes.c_uint32),
        ("verifyDeterminism", ctypes.c_int32),
        ("captureTelemetry", ctypes.c_int32),
        ("genomeA", ctypes.c_float * 6),
        ("genomeB", ctypes.c_float * 6),
    ]


class CE_InvariantReport(ctypes.Structure):
    _fields_ = [
        ("passed", ctypes.c_int32),
        ("finalHash", ctypes.c_uint64),
        ("ticks", ctypes.c_uint32),
        ("nonFiniteKinematics", ctypes.c_int32),
        ("invalidTerritory", ctypes.c_int32),
    ]


class CE_MatchOutcomeView(ctypes.Structure):
    _fields_ = [
        ("complete", ctypes.c_int32),
        ("winnerPlayerId", ctypes.c_int32),
        ("stateHash", ctypes.c_uint64),
        ("ticksSimulated", ctypes.c_uint32),
        ("score0", ctypes.c_int32),
        ("score1", ctypes.c_int32),
    ]


class CE_BodySample(ctypes.Structure):
    _fields_ = [
        ("x", ctypes.c_float),
        ("y", ctypes.c_float),
        ("vx", ctypes.c_float),
        ("vy", ctypes.c_float),
    ]


class MatchCallbacks:
    """Python IDeterministicMatch. Override the methods you simulate."""

    def reset(self, seed: int, player_ids: Sequence[int]) -> None:
        raise NotImplementedError

    def apply(self, player_id: int, tick: int, action: int, x: int, y: int) -> None:
        raise NotImplementedError

    def step(self) -> None:
        raise NotImplementedError

    def state_hash(self) -> int:
        raise NotImplementedError

    def is_complete(self) -> bool:
        raise NotImplementedError

    def outcome(self) -> dict:
        raise NotImplementedError

    def max_ticks(self) -> int:
        raise NotImplementedError

    def snapshot(self) -> bytes:
        raise NotImplementedError

    def restore(self, blob: bytes) -> bool:
        """Return False without changing state when blob is not yours."""
        raise NotImplementedError

    def sample(self, tick: int) -> Optional[dict]:
        """Optional. Return None to skip kinematics and territory checks."""
        return None


class Playtest:
    def __init__(self, library: ctypes.CDLL):
        self.lib = library
        self._bind()

    @classmethod
    def open(cls, path: Optional[str] = None) -> "Playtest":
        lib = ctypes.CDLL(str(find_library(path)))
        return cls(lib)

    def _bind(self) -> None:
        lib = self.lib
        lib.ce_engine_create.restype = ctypes.c_void_p
        lib.ce_engine_create.argtypes = [ctypes.c_float, ctypes.c_float, ctypes.c_uint64]
        lib.ce_engine_destroy.argtypes = [ctypes.c_void_p]
        lib.ce_engine_update.restype = ctypes.c_int
        lib.ce_engine_update.argtypes = [ctypes.c_void_p, ctypes.c_float]
        lib.ce_telemetry_set_enabled.argtypes = [ctypes.c_void_p, ctypes.c_int]
        lib.ce_telemetry_is_enabled.restype = ctypes.c_int
        lib.ce_telemetry_is_enabled.argtypes = [ctypes.c_void_p]
        lib.ce_telemetry_set_metric.restype = ctypes.c_int
        lib.ce_telemetry_set_metric.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_double]
        lib.ce_match_digest_json.restype = ctypes.c_int
        lib.ce_match_digest_json.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
        lib.ce_determinism_verify.restype = ctypes.c_int
        lib.ce_determinism_verify.argtypes = [
            ctypes.c_void_p,
            ctypes.c_uint32,
            ctypes.POINTER(CE_InvariantReport),
        ]
        lib.ce_batch_run.restype = ctypes.c_int
        lib.ce_batch_run.argtypes = [ctypes.POINTER(CE_BatchConfig), ctypes.c_char_p, ctypes.c_int]
        lib.ce_batch_run_match.restype = ctypes.c_int
        lib.ce_batch_run_match.argtypes = [
            ctypes.c_void_p,
            ctypes.POINTER(CE_BatchConfig),
            ctypes.c_char_p,
            ctypes.c_int,
        ]
        lib.ce_ffi_version.restype = ctypes.c_char_p

    def version(self) -> str:
        return self.lib.ce_ffi_version().decode("utf-8")

    def run_batch(
        self,
        match_count: int = 4,
        base_seed: int = 1,
        top_k: int = 1,
        snapshot_interval: int = 4,
        genome_a: Optional[Sequence[float]] = None,
        genome_b: Optional[Sequence[float]] = None,
        verify: bool = True,
        capture: bool = True,
    ) -> dict:
        config = _batch_config(
            match_count, base_seed, top_k, snapshot_interval, genome_a, genome_b, verify, capture
        )
        return _read_json(self.lib.ce_batch_run, ctypes.byref(config))

    def run_match(
        self,
        callbacks: MatchCallbacks,
        match_count: int = 1,
        base_seed: int = 1,
        top_k: int = 1,
        snapshot_interval: int = 4,
        genome_a: Optional[Sequence[float]] = None,
        genome_b: Optional[Sequence[float]] = None,
    ) -> dict:
        bridge = _CallbackBridge(callbacks)
        config = _batch_config(
            match_count, base_seed, top_k, snapshot_interval, genome_a, genome_b, True, True
        )
        ops = bridge.ops()
        return _read_json(self.lib.ce_batch_run_match, ctypes.byref(ops), ctypes.byref(config))

    def open_engine(self, width: float = 1600.0, height: float = 900.0, seed: int = 1) -> "Engine":
        handle = self.lib.ce_engine_create(width, height, seed)
        if not handle:
            raise RuntimeError("ce_engine_create failed")
        return Engine(self.lib, handle)


class Engine:
    def __init__(self, lib: ctypes.CDLL, handle: int):
        self.lib = lib
        self.handle = handle

    def update(self, dt: float = 1.0 / 30.0) -> int:
        return int(self.lib.ce_engine_update(self.handle, dt))

    def set_telemetry(self, enabled: bool) -> None:
        self.lib.ce_telemetry_set_enabled(self.handle, 1 if enabled else 0)

    def set_metric(self, name: str, value: float) -> bool:
        return self.lib.ce_telemetry_set_metric(self.handle, name.encode("utf-8"), float(value)) == 1

    def digest(self) -> dict:
        buf = ctypes.create_string_buffer(1 << 16)
        size = self.lib.ce_match_digest_json(self.handle, buf, len(buf))
        if size < 0:
            raise RuntimeError("ce_match_digest_json failed")
        return json.loads(buf.value.decode("utf-8"))

    def verify(self, interval: int = 4) -> dict:
        report = CE_InvariantReport()
        code = self.lib.ce_determinism_verify(self.handle, interval, ctypes.byref(report))
        return {
            "code": int(code),
            "passed": bool(report.passed),
            "finalHash": int(report.finalHash),
            "ticks": int(report.ticks),
            "nonFiniteKinematics": bool(report.nonFiniteKinematics),
            "invalidTerritory": bool(report.invalidTerritory),
        }

    def close(self) -> None:
        if self.handle:
            self.lib.ce_engine_destroy(self.handle)
            self.handle = 0

    def __enter__(self) -> "Engine":
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        self.close()


def _weights(values: Optional[Sequence[float]]) -> ctypes.Array:
    raw = [0.0] * 6
    if values:
        for i, value in enumerate(list(values)[:6]):
            raw[i] = float(value)
    return (ctypes.c_float * 6)(*raw)


def _batch_config(
    match_count: int,
    base_seed: int,
    top_k: int,
    snapshot_interval: int,
    genome_a: Optional[Sequence[float]],
    genome_b: Optional[Sequence[float]],
    verify: bool,
    capture: bool,
) -> CE_BatchConfig:
    config = CE_BatchConfig()
    config.matchCount = match_count
    config.baseSeed = base_seed
    config.topK = top_k
    config.snapshotInterval = snapshot_interval
    config.verifyDeterminism = 1 if verify else 0
    config.captureTelemetry = 1 if capture else 0
    config.genomeA = _weights(genome_a)
    config.genomeB = _weights(genome_b)
    return config


def _read_json(fn, *args) -> dict:
    buf = ctypes.create_string_buffer(1 << 20)
    size = fn(*args, buf, len(buf))
    if size < 0:
        raise RuntimeError("batch JSON call failed")
    return json.loads(buf.value.decode("utf-8"))


class _CallbackBridge:
    def __init__(self, callbacks: MatchCallbacks):
        self.callbacks = callbacks
        self._self = ctypes.py_object(self)
        self._pointer = ctypes.pointer(self._self)

        def reset(userdata, seed, players, count):
            bridge = _unwrap(userdata)
            ids = [int(players[i]) for i in range(count)] if players and count else []
            bridge.callbacks.reset(int(seed), ids)

        def apply(userdata, player_id, tick, action, x, y):
            _unwrap(userdata).callbacks.apply(int(player_id), int(tick), int(action), int(x), int(y))

        def step(userdata):
            _unwrap(userdata).callbacks.step()

        def state_hash(userdata):
            return int(_unwrap(userdata).callbacks.state_hash())

        def is_complete(userdata):
            return 1 if _unwrap(userdata).callbacks.is_complete() else 0

        def outcome(userdata, out):
            data = _unwrap(userdata).callbacks.outcome()
            out[0].complete = 1 if data.get("complete") else 0
            out[0].winnerPlayerId = int(data.get("winnerPlayerId", -1))
            out[0].stateHash = int(data.get("stateHash", 0))
            out[0].ticksSimulated = int(data.get("ticksSimulated", 0))
            scores = data.get("scores") or [0, 0]
            out[0].score0 = int(scores[0]) if scores else 0
            out[0].score1 = int(scores[1]) if len(scores) > 1 else 0

        def max_ticks(userdata):
            return int(_unwrap(userdata).callbacks.max_ticks())

        def snapshot(userdata, buf, buf_size):
            blob = _unwrap(userdata).callbacks.snapshot()
            if not buf or buf_size <= 0:
                return len(blob)
            if len(blob) > buf_size:
                return -1
            ctypes.memmove(buf, blob, len(blob))
            return len(blob)

        def restore(userdata, buf, length):
            blob = b"" if not buf or length <= 0 else ctypes.string_at(buf, length)
            return 1 if _unwrap(userdata).callbacks.restore(blob) else 0

        def sample(userdata, tick, bodies, body_cap, body_count, territory, territory_cap, territory_count):
            probed = _unwrap(userdata).callbacks.sample(int(tick))
            if probed is None:
                return 0
            kin = probed.get("kinematics") or []
            shares = probed.get("territory") or []
            n_kin = min(len(kin), body_cap)
            n_share = min(len(shares), territory_cap)
            for i in range(n_kin):
                bodies[i].x = float(kin[i][0])
                bodies[i].y = float(kin[i][1])
                bodies[i].vx = float(kin[i][2])
                bodies[i].vy = float(kin[i][3])
            for i in range(n_share):
                territory[i] = float(shares[i])
            body_count[0] = n_kin
            territory_count[0] = n_share
            return 1

        reset_fn = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint32), ctypes.c_int)
        apply_fn = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_int32, ctypes.c_int32)
        step_fn = ctypes.CFUNCTYPE(None, ctypes.c_void_p)
        hash_fn = ctypes.CFUNCTYPE(ctypes.c_uint64, ctypes.c_void_p)
        complete_fn = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p)
        outcome_fn = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.POINTER(CE_MatchOutcomeView))
        max_fn = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)
        snap_fn = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint8), ctypes.c_int)
        restore_fn = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint8), ctypes.c_int)
        sample_fn = ctypes.CFUNCTYPE(
            ctypes.c_int,
            ctypes.c_void_p,
            ctypes.c_uint32,
            ctypes.POINTER(CE_BodySample),
            ctypes.c_int,
            ctypes.POINTER(ctypes.c_int),
            ctypes.POINTER(ctypes.c_float),
            ctypes.c_int,
            ctypes.POINTER(ctypes.c_int),
        )
        self._keep = (
            reset_fn(reset),
            apply_fn(apply),
            step_fn(step),
            hash_fn(state_hash),
            complete_fn(is_complete),
            outcome_fn(outcome),
            max_fn(max_ticks),
            snap_fn(snapshot),
            restore_fn(restore),
            sample_fn(sample),
        )

    def ops(self) -> ctypes.Structure:
        fields = [
            ("userdata", ctypes.c_void_p),
            ("reset", type(self._keep[0])),
            ("apply", type(self._keep[1])),
            ("step", type(self._keep[2])),
            ("state_hash", type(self._keep[3])),
            ("is_complete", type(self._keep[4])),
            ("outcome", type(self._keep[5])),
            ("max_ticks", type(self._keep[6])),
            ("snapshot", type(self._keep[7])),
            ("restore", type(self._keep[8])),
            ("sample", type(self._keep[9])),
        ]
        ops_type = type("CE_MatchOps", (ctypes.Structure,), {"_fields_": fields})
        ops = ops_type()
        ops.userdata = ctypes.cast(self._pointer, ctypes.c_void_p)
        (
            ops.reset,
            ops.apply,
            ops.step,
            ops.state_hash,
            ops.is_complete,
            ops.outcome,
            ops.max_ticks,
            ops.snapshot,
            ops.restore,
            ops.sample,
        ) = self._keep
        self._ops = ops
        return ops


def _unwrap(userdata):
    return ctypes.cast(userdata, ctypes.POINTER(ctypes.py_object)).contents.value
