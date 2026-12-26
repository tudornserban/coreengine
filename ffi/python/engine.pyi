"""
CoreEngine Python bindings stub.

Usage with ctypes:

    from ctypes import CDLL, c_float, c_int, c_uint64, c_char_p, create_string_buffer
    import ctypes

    lib = CDLL("libcoreengine_ffi.dylib")  # or .so / .dll

    lib.ce_engine_create.restype = ctypes.c_void_p
    lib.ce_engine_create.argtypes = [c_float, c_float, c_uint64]

    lib.ce_engine_destroy.restype = None
    lib.ce_engine_destroy.argtypes = [ctypes.c_void_p]

    lib.ce_engine_update.restype = c_int
    lib.ce_engine_update.argtypes = [ctypes.c_void_p, c_float]

    lib.ce_unit_spawn.restype = c_int
    lib.ce_unit_spawn.argtypes = [ctypes.c_void_p, c_int, c_float, c_float]

    lib.ce_timer_has_charge.restype = c_int
    lib.ce_timer_has_charge.argtypes = [ctypes.c_void_p, c_int]

    lib.ce_timer_get_progress.restype = c_float
    lib.ce_timer_get_progress.argtypes = [ctypes.c_void_p, c_int]

    lib.ce_timer_grant_charge.restype = c_int
    lib.ce_timer_grant_charge.argtypes = [ctypes.c_void_p, c_int]

    lib.ce_last_result.restype = c_int
    lib.ce_last_result.argtypes = [ctypes.c_void_p]

    lib.ce_snapshot_get_json.restype = c_int
    lib.ce_snapshot_get_json.argtypes = [ctypes.c_void_p, c_char_p, c_int]

    lib.ce_ffi_version.restype = c_char_p
    lib.ce_ffi_version.argtypes = []

    lib.ce_engine_get_seed.restype = c_uint64
    lib.ce_engine_get_seed.argtypes = [ctypes.c_void_p]

    lib.ce_engine_reset.restype = None
    lib.ce_engine_reset.argtypes = [ctypes.c_void_p]

    AccelFn = ctypes.CFUNCTYPE(
        None,
        ctypes.c_float,
        ctypes.c_float,
        ctypes.c_float,
        ctypes.c_float,
        ctypes.c_int,
        ctypes.c_float,
        ctypes.POINTER(ctypes.c_float),
        ctypes.POINTER(ctypes.c_float),
        ctypes.c_void_p,
    )
    lib.ce_behavior_register_accel.restype = ctypes.c_int
    lib.ce_behavior_register_accel.argtypes = [
        ctypes.c_char_p,
        AccelFn,
        ctypes.c_void_p,
    ]

    # Create engine (opaque handle must stay c_void_p — do not pass as bare int)
    engine = lib.ce_engine_create(1600.0, 900.0, 0)

    # Tick until charge (or call ce_timer_grant_charge in tests)
    while lib.ce_timer_has_charge(engine, 1) == 0:
        lib.ce_engine_update(engine, 1.0 / 30.0)

    lib.ce_unit_spawn(engine, 1, 400.0, 450.0)

    # JSON snapshot
    buf = create_string_buffer(65536)
    lib.ce_snapshot_get_json(engine, buf, 65536)
    print(buf.value.decode("utf-8"))

    print(lib.ce_ffi_version().decode("utf-8"))

    lib.ce_engine_destroy(engine)
"""

# Type stubs for IDE support (implement with ctypes or cffi as above)

def ce_engine_create(mapWidth: float, mapHeight: float, rngSeed: int) -> int: ...
def ce_engine_destroy(engine: int) -> None: ...
def ce_engine_update(engine: int, deltaTime: float) -> int: ...
def ce_engine_reset(engine: int) -> None: ...
def ce_engine_get_seed(engine: int) -> int: ...
def ce_unit_spawn(engine: int, teamId: int, x: float, y: float) -> int: ...
def ce_unit_count(engine: int) -> int: ...
def ce_unit_set_behavior(engine: int, index: int, behaviorName: str) -> int: ...
def ce_field_query(engine: int, x: float, y: float) -> float: ...
def ce_snapshot_get_json(engine: int, buffer: bytes, bufferSize: int) -> int: ...
def ce_timer_has_charge(engine: int, teamId: int) -> int: ...
def ce_timer_get_progress(engine: int, teamId: int) -> float: ...
def ce_timer_grant_charge(engine: int, teamId: int) -> int: ...
def ce_last_result(engine: int) -> int: ...
def ce_territory_get_pct(engine: int, teamId: int) -> float: ...
# CE_AccelFn = CFUNCTYPE(None, c_float, c_float, c_float, c_float, c_int, c_float,
#                        POINTER(c_float), POINTER(c_float), c_void_p)
def ce_behavior_register(name: bytes) -> None: ...
def ce_behavior_register_accel(name: bytes, fn: int, userdata: int) -> int: ...
def ce_behavior_list(buffer: bytes, buffer_size: int) -> int: ...
def ce_version() -> str: ...
def ce_ffi_version() -> str: ...
def ce_telemetry_set_enabled(engine: int, enabled: int) -> None: ...
def ce_telemetry_is_enabled(engine: int) -> int: ...
def ce_telemetry_set_metric(engine: int, name: bytes, value: float) -> int: ...
def ce_match_digest_json(engine: int, buffer: bytes, bufferSize: int) -> int: ...
def ce_determinism_verify(engine: int, snapshotInterval: int, out: int) -> int: ...
def ce_batch_run(config: int, buffer: bytes, bufferSize: int) -> int: ...
def ce_batch_run_match(ops: int, config: int, buffer: bytes, bufferSize: int) -> int: ...
