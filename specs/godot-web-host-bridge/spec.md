# CoreEngine WebAssembly + Godot 4 HTML5 JSON Host Bridge

- **Feature ID:** `godot-web-host-bridge`
- **Epic:** `platform-godot-web`
- **Status:** Spec Ready
- **Scope:** Platform adapters (`platform/web/`, `platform/godot/addons/coreengine_web_bridge/`), CMake web-host helper (`cmake/CoreEngineWebHost.cmake`), standalone tests (`platform/web/tests/`, `platform/godot/tests/web_bridge_test.gd`), and integration documentation. **Zero changes to `core/*`, `ffi/*`, or CoreEngine root `CMakeLists.txt`.**

---

## 1. Goals & Architecture

Provide a generic, reusable WebAssembly + Godot 4 HTML5 JSON Host Bridge so any Pattern B CoreEngine + Godot 4 game (*Riot-Jam*, *Rational Insanity*, *Misspellcasters*, *VenusWars*, *Sillage*, etc.) can compile its C++ `HostSession` to Emscripten WASM and run in-browser on itch.io with:

- Zero custom Godot engine builds (standard Godot 4 Web export template + `JavaScriptBridge`).
- Zero `SharedArrayBuffer` / COOP / COEP header requirements (single-threaded Emscripten build, `-sUSE_PTHREADS=0`).
- Zero `JavaScriptBridge.eval()` calls (uses `JavaScriptBridge.get_interface()` so quotes, newlines, backslashes, and Unicode pass safely).
- Zero changes to `core/*`, `ffi/*`, or CoreEngine's root `CMakeLists.txt`.
- Full native desktop + headless CI testability without requiring Emscripten installed on every runner.

### Data Flow (Browser Runtime)

```text
Godot 4 HTML5 Client (GDScript)
  └─ CoreWebHostBridge (WebHostBridge.gd)
       └─ JavaScriptBridge.get_interface("CoreEngineWebHost")
            └─ coreengine_web_host_loader.js (window.CoreEngineWebHost)
                 └─ Emscripten Module.ccall(...)
                      └─ platform/web/CoreEngineWebHost.h (extern "C" ABI)
                           └─ Game C++ HostSession (Pattern B JSON-in / JSON-out)
                                └─ CoreEngine core/* (pure C++17 simulation)
```

---

## 2. Implementer Scope & Allowed Write Paths

### Allowed Write Paths (for `IMPLEMENTING`)

New files:
- `platform/web/CoreEngineWebHost.h`
- `platform/web/coreengine_web_host_loader.js`
- `platform/web/README.md`
- `platform/web/tests/test_web_host_abi.cpp`
- `platform/web/tests/test_loader.mjs`
- `cmake/CoreEngineWebHost.cmake`
- `platform/godot/addons/coreengine_web_bridge/plugin.cfg`
- `platform/godot/addons/coreengine_web_bridge/plugin.gd`
- `platform/godot/addons/coreengine_web_bridge/WebHostBridge.gd`
- `platform/godot/addons/coreengine_web_bridge/README.md`
- `platform/godot/tests/web_bridge_test.gd`

Modified files:
- `docs/GODOT_INTEGRATION_GUIDE.md`
- `docs/GAME_SEEDS_INTEGRATION.md`
- `docs/CHANGELOG.md`
- `README.md`
- `docs/strategic/_index/manifest.json` (regenerated via `python3 scripts/workflow.py kb-index`)

### Forbidden Paths

- `core/`
- `ffi/`
- `CMakeLists.txt`
- `docs/agentic/modules/`
- `scripts/`
- `platform/godot/addons/coreengine_tooltips/` (existing addon remains untouched)
- `platform/godot/tests/tooltip_core_test.gd` (existing test remains untouched)

---

## 3. Component Design

### 3.1 `platform/web/CoreEngineWebHost.h`

Header-only pure C++17 STL bridge (no `core/*`, no OS/UI headers).

#### Emscripten Portability Guard
```cpp
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define COREENGINE_WEB_HOST_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define COREENGINE_WEB_HOST_EXPORT
#endif
```
This lets native C++ compilers (`c++ -std=c++17`) compile and test the exact same C ABI without Emscripten.

#### Exported `extern "C"` ABI (4 Functions)

| Symbol | Signature | Contract |
|--------|-----------|----------|
| `coreengine_web_host_init` | `int coreengine_web_host_init(const char* data_dir)` | Resets any prior session, clears `last_error`, initializes a new session with `data_dir ? std::string(data_dir) : std::string()`. Returns `1` on success, `0` on failure (populating `last_error` and leaving host uninitialized). Catches `const std::exception&` and `...`. |
| `coreengine_web_host_last_error` | `const char* coreengine_web_host_last_error()` | Returns pointer to static `std::string::c_str()` holding the last error (`""` if none). Never returns `nullptr`. |
| `coreengine_web_host_dispatch` | `const char* coreengine_web_host_dispatch(const char* request_json)` | Returns single-line JSON string backed by static `std::string::c_str()` (valid until the next `dispatch` or `reset`). Strips trailing `\r`/`\n` from handler output so responses stay single-line. If uninitialized or `request_json == nullptr` or handler throws, sets `last_error` and returns `{"ok":false,"error":"<escaped>"}`. Never returns `nullptr`, never leaks C++ exceptions. |
| `coreengine_web_host_reset` | `void coreengine_web_host_reset()` | Destroys active session (or invokes `ResetFn` inside `try/catch (...)`), marks host uninitialized, clears `last_error` and static response buffer. Safe to call repeatedly or when already uninitialized. |

#### JSON Error Sanitization
Provide `coreengine::web_host::detail::EscapeJsonString(const std::string&)` and `MakeErrorJson(const std::string&)` escaping `\`, `"`, `\b`, `\f`, `\n`, `\r`, `\t`, and control characters `< 0x20` as `\u00XX`, guaranteeing valid single-line JSON output even when exception messages contain quotes or newlines.

#### Registration Macros

1. **`COREENGINE_REGISTER_JSON_WEB_HOST(SessionClass)`**
   - For standard Pattern B game sessions exposing:
     - Default constructor
     - `bool Initialize(const std::string& dataDir, std::string* outError)`
     - `std::string HandleCommandJson(const std::string& requestLine, bool* outShouldQuit)`
   - Owns a translation-unit-local `std::unique_ptr<SessionClass>` plus static `last_error` and `last_response` strings and defines all 4 `extern "C"` functions.
   - Passes a local `bool shouldQuit = false;` to `HandleCommandJson` without terminating the WASM runtime.

2. **`COREENGINE_REGISTER_WEB_HOST_FUNCS(InitFn, DispatchFn, ResetFn)`**
   - For custom C++ host adapters whose signatures differ from Pattern B `SessionClass`.
   - Expected call signatures:
     - `InitFn(const std::string& dataDir, std::string* outError) -> bool`
     - `DispatchFn(const std::string& requestJson) -> std::string`
     - `ResetFn() -> void`
   - Tracks an internal `bool initialized` flag (invoking `ResetFn()` before re-init and rejecting `dispatch` when uninitialized or after `coreengine_web_host_reset()`).
   - Shares the same exception-safety and JSON error-escaping helpers as `COREENGINE_REGISTER_JSON_WEB_HOST`.

*(Design note: share common state/error/dispatch logic in a small internal helper namespace `coreengine::web_host::detail` so both macros have identical null-guard, trailing-newline-strip, and exception-safety semantics.)*

---

### 3.2 `cmake/CoreEngineWebHost.cmake`

Provides a single reusable CMake function:

```cmake
coreengine_add_web_host(<target>
    SOURCES <src1> [<src2> ...]
    [LINK_LIBRARIES <lib1> [<lib2> ...]]
    [INCLUDE_DIRECTORIES <dir1> [<dir2> ...]]
    [COMPILE_DEFINITIONS <def1> [<def2> ...]]
    [EMBED_DATA_DIR <dir>]
    [EMBED_MOUNT_PATH </data>]
    [EXPORT_NAME <CoreEngineHostModule>]
    [INITIAL_MEMORY <33554432>]
    [EXTRA_LINK_FLAGS <flag1> [<flag2> ...]]
)
```

#### Behavior
- **When `NOT EMSCRIPTEN`:** emits `message(STATUS "coreengine_add_web_host(${target}): skipping (not an Emscripten build)")` and returns cleanly with zero error, allowing consumer games to include and call it unconditionally alongside desktop targets.
- **When `EMSCRIPTEN`:**
  - Requires non-empty `SOURCES` (`FATAL_ERROR` otherwise).
  - Defaults: `EMBED_MOUNT_PATH = "/data"`, `EXPORT_NAME = "CoreEngineHostModule"`, `INITIAL_MEMORY = 33554432`.
  - Calls `add_executable(${target} ${CE_WEB_SOURCES})`, sets `cxx_std_17`, and sets target property `SUFFIX ".js"`.
  - Applies `LINK_LIBRARIES`, `INCLUDE_DIRECTORIES`, and `COMPILE_DEFINITIONS` when provided.
  - Applies Emscripten link options (`target_link_options(${target} PRIVATE ...)`):
    - `-sMODULARIZE=1`
    - `-sEXPORT_NAME=${CE_WEB_EXPORT_NAME}`
    - `-sEXPORTED_FUNCTIONS=['_coreengine_web_host_init','_coreengine_web_host_last_error','_coreengine_web_host_dispatch','_coreengine_web_host_reset','_malloc','_free']`
    - `-sEXPORTED_RUNTIME_METHODS=['ccall','cwrap','UTF8ToString']`
    - `-sALLOW_MEMORY_GROWTH=1`
    - `-sINITIAL_MEMORY=${CE_WEB_INITIAL_MEMORY}`
    - `-sENVIRONMENT=web,worker,node` (enables Node.js CI smoke tests on the exact same WASM artifact)
    - `-sNO_EXIT_RUNTIME=1`
    - `-sUSE_PTHREADS=0` (single-threaded; zero `SharedArrayBuffer` / COOP / COEP headers required for itch.io)
    - If `EMBED_DATA_DIR` is provided: validates the path exists (`FATAL_ERROR` if missing) and appends `"SHELL:--embed-file \"${CE_WEB_EMBED_DATA_DIR}@${CE_WEB_EMBED_MOUNT_PATH}\""`.
    - Appends `EXTRA_LINK_FLAGS` when provided.

---

### 3.3 `platform/web/coreengine_web_host_loader.js`

Zero-dependency browser + Node.js-testable JS loader.

#### Configuration
Reads optional `globalScope.COREENGINE_WEB_HOST_CONFIG` (in browsers, `window.COREENGINE_WEB_HOST_CONFIG`):
```js
{
  moduleFactoryName: "CoreEngineHostModule",
  dataDir: "/data",
  globalName: "CoreEngineWebHost"
}
```

#### Public Host Object API (`window.CoreEngineWebHost` / configured `globalName`)
Attached synchronously at script load time so Godot can query it immediately:
- `isReady() -> boolean`: `true` iff Emscripten module resolved AND `coreengine_web_host_init(dataDir)` returned `1` AND not reset.
- `getError() -> string`: latest initialization or runtime error (`""` when healthy).
- `dispatch(requestJsonString) -> string`:
  - If not ready: returns `JSON.stringify({ ok: false, error: currentError || "CoreEngine web host is not ready" })`.
  - Calls `mod.ccall("coreengine_web_host_dispatch", "string", ["string"], [String(requestJsonString == null ? "" : requestJsonString)])`.
  - Catches any exception and returns `JSON.stringify({ ok: false, error: String(err && err.message ? err.message : err) })`.
- `reset() -> void`:
  - If module exists, invokes `mod.ccall("coreengine_web_host_reset", null, [], [])` inside `try/catch`, sets `ready = false`.
- `init(moduleFactory, dataDirOverride) -> Promise<boolean>`:
  - Supports explicit / deferred initialization and re-initialization after `reset()`.
  - Calls `Promise.resolve().then(() => moduleFactory())`, validates `mod && typeof mod.ccall === "function"`, invokes `mod.ccall("coreengine_web_host_init", "number", ["string"], [effectiveDataDir])`.
  - If return value `!== 1`, reads `coreengine_web_host_last_error`, stores it, sets `ready = false`, resolves to `false`.
  - On exception/rejection, stores error message, sets `ready = false`, resolves to `false` (no unhandled rejection).
  - Updates `host.readyPromise`.
- `readyPromise`: `Promise<boolean>` resolving to `true` on success or `false` on failure.

#### Auto-Init & Module Exports
- When loaded in a browser (where `window` exists), installs the host on `window[globalName]` immediately and auto-calls `host.init(window[moduleFactoryName], dataDir)` if `typeof window[moduleFactoryName] === "function"`; otherwise records `"Module factory '<name>' not found"` and sets `readyPromise = Promise.resolve(false)` (while still allowing a later explicit `host.init(...)`).
- Exports `{ createWebHostController, installWebHost }` via `module.exports` when `typeof module !== "undefined" && module.exports` so Node.js tests can verify every branch in isolation.

---

### 3.4 `platform/godot/addons/coreengine_web_bridge/`

#### Files
- `plugin.cfg`: Standard Godot 4 addon metadata (`name="CoreEngine Web Host Bridge"`, `version="1.0.0"`, `script="plugin.gd"`).
- `plugin.gd`: Optional `@tool extends EditorPlugin` (does **not** force a colliding autoload singleton; games instantiate `CoreWebHostBridge` directly or inside their own `RunSessionBridge` autoload).
- `README.md`: Setup guide, `Head Include` example, itch.io checklist, and headless mock testing guide.
- `WebHostBridge.gd`:

```gdscript
class_name CoreWebHostBridge
extends RefCounted
```

#### `CoreWebHostBridge` API
- `var global_name: String = "CoreEngineWebHost"`
- `var _mock_interface: Variant = null`
- `func _init(p_global_name: String = "CoreEngineWebHost") -> void`
- `func set_mock_interface(mock: Variant) -> void` — injects a mock host object for deterministic headless desktop testing (pass `null` to clear).
- `static func is_web_platform() -> bool` — returns `OS.has_feature("web")`.
- `func is_ready() -> bool` — resolves `_mock_interface` or `JavaScriptBridge.get_interface(global_name)` (when `is_web_platform()`), returns `false` if unavailable, else `bool(host.isReady())`.
- `func get_error() -> String` — returns diagnostic error when unavailable, else `str(host.getError())`.
- `func dispatch_json(request_json: String) -> String`:
  - Never uses `JavaScriptBridge.eval()`.
  - If host unavailable: returns `JSON.stringify({"ok": false, "error": get_error()})`.
  - If not `bool(host.isReady())`: returns `JSON.stringify({"ok": false, "error": err_or_default})`.
  - Calls `host.dispatch(request_json)`; if result is `null`, returns `JSON.stringify({"ok": false, "error": "Web host returned null response"})`; else returns `str(raw)`.
- `func dispatch_dict(cmd_dict: Dictionary) -> Dictionary`:
  - Encodes `JSON.stringify(cmd_dict)` -> `dispatch_json()` -> `JSON.parse_string()`.
  - If parsed result is `null` or not a `Dictionary`, returns `{"ok": false, "error": "Invalid JSON response from web host", "raw": raw}`.
- `func reset() -> void` — calls `host.reset()` if host is available.
- `static func build_html_head_include(host_js_filename: String, data_dir: String = "/data", loader_js_filename: String = "coreengine_web_host_loader.js", module_factory_name: String = "CoreEngineHostModule", global_name: String = "CoreEngineWebHost") -> String`:
  - Generates the exact HTML snippet for Godot 4 Web export's **Head Include** field configuring `window.COREENGINE_WEB_HOST_CONFIG` and loading `host_js_filename` followed by `loader_js_filename`.

---

### 3.5 Documentation Updates

- `platform/web/README.md`: Concise reference for `CoreEngineWebHost.h`, `cmake/CoreEngineWebHost.cmake`, and `coreengine_web_host_loader.js`.
- `docs/GODOT_INTEGRATION_GUIDE.md`: Add a **WebAssembly HTML5 Host Bridge (`coreengine_web_bridge`)** section covering C++ `COREENGINE_REGISTER_JSON_WEB_HOST`, CMake `coreengine_add_web_host`, Godot Web Export `Head Include`, wiring `CoreWebHostBridge` inside a Pattern B `RunSessionBridge`, itch.io zero-COOP/COEP notes, and headless test commands.
- `docs/GAME_SEEDS_INTEGRATION.md`: List `platform/godot/addons/coreengine_web_bridge/` and `platform/web/` under the Godot 4 / Web adapters section.
- `README.md`: Update the top-level directory tree (`platform/` and `cmake/`) to mention `platform/web` and `CoreEngineWebHost.cmake`.
- `docs/CHANGELOG.md`: Add a dated entry documenting the new `platform/web/` + `cmake/CoreEngineWebHost.cmake` + `platform/godot/addons/coreengine_web_bridge/` adapter.
- Refresh `docs/strategic/_index/manifest.json` via `python3 scripts/workflow.py kb-index`.

---

## 4. Acceptance Criteria & Test Contract

### Automated Test Suites

1. **Native C++ ABI Test (`platform/web/tests/test_web_host_abi.cpp`):**
   - Compiles cleanly with `-std=c++17 -Wall -Wextra -Werror` without Emscripten.
   - Exercises both `COREENGINE_REGISTER_JSON_WEB_HOST` (default build) and `COREENGINE_REGISTER_WEB_HOST_FUNCS` (via `-DCOREENGINE_TEST_FUNCS_MACRO`, plus direct helper verification in default build):
     - Uninitialized dispatch returns valid JSON `{"ok":false,"error":"..."}` and sets `last_error`.
     - Init failure returns `0`, populates `last_error`, keeps host uninitialized.
     - Init throwing `std::runtime_error` or unknown type returns `0`, populates `last_error`, leaks zero exceptions.
     - Init with `nullptr` `data_dir` succeeds/fails safely without dereferencing null.
     - Init success returns `1` and clears `last_error`.
     - Dispatch valid JSON returns single-line response (trailing `\r\n` stripped).
     - Dispatch with `nullptr` returns valid JSON error without crashing.
     - Dispatch throwing `std::runtime_error` containing quotes/backslashes/newlines returns valid escaped single-line JSON `{"ok":false,"error":"..."}`.
     - Dispatch throwing non-`std::exception` returns valid JSON error.
     - Re-init destroys previous session cleanly before constructing the replacement.
     - `coreengine_web_host_reset()` destroys session, clears `last_error`, rejects subsequent dispatch, and is idempotent.

2. **Node.js Loader Contract Test (`platform/web/tests/test_loader.mjs`):**
   - Uses Node built-in `assert` (zero npm dependencies).
   - Verifies auto-init with custom `COREENGINE_WEB_HOST_CONFIG`, `readyPromise`, `isReady()`, `getError()`, `dispatch()` passthrough (including quotes, newlines, Unicode), init failure (`rc === 0`) error propagation via `coreengine_web_host_last_error`, factory rejection handling without unhandled promise rejection, deferred `init()` when factory loads late, `ccall` exception wrapping to `{"ok":false,"error":"..."}`, and `reset()`.

3. **Godot Headless Bridge Test (`platform/godot/tests/web_bridge_test.gd`):**
   - Runs via `godot --headless --path platform/godot/tests -s res://web_bridge_test.gd` and exits `0` printing `OK`.
   - Verifies desktop `is_web_platform() == false` fallback behavior, mock JS interface ready/unready states, `dispatch_json` and `dispatch_dict` round-trip with quotes/newlines/backslashes/Unicode, malformed JSON and `null` response fault handling, `reset()` forwarding, and `build_html_head_include()` output.

4. **CMake No-Op Sanity Check:**
   - Verify `cmake/CoreEngineWebHost.cmake` parses cleanly and `coreengine_add_web_host()` safely no-ops on non-Emscripten builds.

---

## 5. Verification Commands

All commands run from the CoreEngine repository root:

```bash
# 1. Native C++ Web Host ABI tests (both registration macros)
c++ -std=c++17 -Wall -Wextra -Werror -I. platform/web/tests/test_web_host_abi.cpp -o /tmp/test_web_host_abi && /tmp/test_web_host_abi
c++ -std=c++17 -Wall -Wextra -Werror -DCOREENGINE_TEST_FUNCS_MACRO -I. platform/web/tests/test_web_host_abi.cpp -o /tmp/test_web_host_funcs_abi && /tmp/test_web_host_funcs_abi

# 2. Node.js Web Host Loader contract test
node platform/web/tests/test_loader.mjs

# 3. Godot 4 headless platform tests (new + existing)
godot --headless --path platform/godot/tests -s res://web_bridge_test.gd
godot --headless --path platform/godot/tests -s res://tooltip_core_test.gd

# 4. CMake helper non-Emscripten parse + no-op check
cmake -P /dev/stdin <<'EOF'
include(cmake/CoreEngineWebHost.cmake)
coreengine_add_web_host(dummy_web_host SOURCES dummy.cpp)
EOF

# 5. CoreEngine repository gates
./scripts/check-module-deps.sh
python3 scripts/test_check_module_deps.py
./scripts/check_docs_links.py
python3 scripts/test_check_docs_links.py
ctest --test-dir build --output-on-failure

# 6. Refresh knowledge index
AGENT_WORKFLOW_ROOT=/Users/tudorserban/Work/Separate/AgentWorkflowAdaptations python3 scripts/workflow.py kb-index
```

An isolated `reviewer` audit must return `PASS` before advancing to `FEATURE_READY`.
