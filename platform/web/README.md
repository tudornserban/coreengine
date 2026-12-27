# CoreEngine WebAssembly Host Bridge (`platform/web/`)

Reusable C++17 + JavaScript bridge for compiling any Pattern B CoreEngine game's JSON `HostSession` to single-threaded Emscripten WebAssembly (zero `SharedArrayBuffer` / COOP / COEP headers required).

---

## Components

### 1. [`CoreEngineWebHost.h`](CoreEngineWebHost.h)

Header-only pure C++17 STL bridge (zero `core/*`, OS, SDL, or Godot headers) exposing four `extern "C"` functions:

| Symbol | Signature | Behavior |
|--------|-----------|----------|
| `coreengine_web_host_init` | `int coreengine_web_host_init(const char* data_dir)` | Resets prior session, initializes new session with `data_dir` (`""` if `nullptr`), returns `1` on success or `0` on failure (populating `last_error`). |
| `coreengine_web_host_last_error` | `const char* coreengine_web_host_last_error()` | Returns static string pointer to latest error (`""` when healthy; never `nullptr`). |
| `coreengine_web_host_dispatch` | `const char* coreengine_web_host_dispatch(const char* request_json)` | Dispatches one JSON command and returns a single-line JSON response (trailing `\r`/`\n` stripped). Returns `{"ok":false,"error":"<escaped>"}` on error or C++ exception. |
| `coreengine_web_host_reset` | `void coreengine_web_host_reset()` | Destroys active session, clears `last_error` and response buffers; safe to call repeatedly. |

#### Registration Macros

- **`COREENGINE_REGISTER_JSON_WEB_HOST(SessionClass)`** — for standard Pattern B sessions with a default constructor, `bool Initialize(const std::string& dataDir, std::string* outError)`, and `std::string HandleCommandJson(const std::string& requestLine, bool* outShouldQuit)`.
- **`COREENGINE_REGISTER_WEB_HOST_FUNCS(InitFn, DispatchFn, ResetFn)`** — for custom host adapters with custom free-function hooks.

```cpp
#include "platform/web/CoreEngineWebHost.h"
#include "MyGameHostSession.h"

COREENGINE_REGISTER_JSON_WEB_HOST(MyGameHostSession)
```

---

### 2. [`cmake/CoreEngineWebHost.cmake`](../../cmake/CoreEngineWebHost.cmake)

Provides `coreengine_add_web_host(<target> ...)`:
- **Non-Emscripten builds:** logs a status message and returns cleanly (no-op), so games can call it unconditionally alongside desktop targets.
- **Emscripten builds:** creates a `.js` + `.wasm` target with `cxx_std_17`, `-sMODULARIZE=1`, `-sEXPORT_NAME=...`, `-sEXPORTED_FUNCTIONS=...`, `-sEXPORTED_RUNTIME_METHODS=ccall,cwrap,UTF8ToString`, `-sALLOW_MEMORY_GROWTH=1`, `-sENVIRONMENT=web,worker,node`, `-sNO_EXIT_RUNTIME=1`, single-threaded default (no `-pthread`), and optional `--embed-file <dir>@<mount>` via `EMBED_DATA_DIR` / `EMBED_MOUNT_PATH`.

```cmake
include(external/coreengine/cmake/CoreEngineWebHost.cmake)

coreengine_add_web_host(my_game_web_host
    SOURCES src/host/web_main.cpp
    LINK_LIBRARIES my_game_core
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/external/coreengine"
    EMBED_DATA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/data"
    EMBED_MOUNT_PATH "/data"
    EXPORT_NAME "CoreEngineHostModule"
)
```

---

### 3. [`coreengine_web_host_loader.js`](coreengine_web_host_loader.js)

Zero-dependency browser + Node.js-testable JS controller. Reads optional `window.COREENGINE_WEB_HOST_CONFIG`:

```js
window.COREENGINE_WEB_HOST_CONFIG = {
  moduleFactoryName: "CoreEngineHostModule",
  dataDir: "/data",
  globalName: "CoreEngineWebHost",
};
```

Attaches synchronously to `window.CoreEngineWebHost` (or configured `globalName`) exposing:
- `isReady() -> boolean`
- `getError() -> string`
- `dispatch(requestJsonString) -> string`
- `reset() -> void`
- `init(moduleFactory, dataDirOverride) -> Promise<boolean>`
- `readyPromise` (`Promise<boolean>`)

Pairs directly with the Godot 4 addon in [`platform/godot/addons/coreengine_web_bridge/README.md`](../godot/addons/coreengine_web_bridge/README.md).

---

## Standalone Verification

Run from the CoreEngine repository root (no Emscripten required):

```bash
c++ -std=c++17 -Wall -Wextra -Werror -I. platform/web/tests/test_web_host_abi.cpp -o /tmp/test_web_host_abi && /tmp/test_web_host_abi
c++ -std=c++17 -Wall -Wextra -Werror -DCOREENGINE_TEST_FUNCS_MACRO -I. platform/web/tests/test_web_host_abi.cpp -o /tmp/test_web_host_funcs_abi && /tmp/test_web_host_funcs_abi
node platform/web/tests/test_loader.mjs
```
