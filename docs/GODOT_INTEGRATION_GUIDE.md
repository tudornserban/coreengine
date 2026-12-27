# CoreEngine — Godot 4 Integration Guide

Shared Godot 4.x UI and platform adapters under [`platform/godot/`](../platform/godot/addons/coreengine_tooltips/README.md) for CoreEngine-backed games (e.g., *Rational Insanity*, *Misspellcasters*, *Sillage*, *Riot-Jam*).

`core/` remains pure C++17 with zero Godot headers. Games pair `coreengine` (via GDExtension or a Pattern B JSON-stdio host binary) with reusable GDScript addons under `platform/godot/addons/`.

---

## Available Addons

### `coreengine_tooltips` (`platform/godot/addons/coreengine_tooltips/`)

Non-blocking contextual tooltip system implementing the cross-project UX standard:
- **Timing:** `400 ms` initial hover delay (`initial_delay_sec`), `50 ms` fast sibling transfer (`sibling_delay_sec`) within a `200 ms` grace window (`sibling_grace_sec`), and immediate (`0 ms`) dismiss on pointer exit, mouse press, or drag.
- **Click-through overlay:** `CanvasLayer` (`layer = 100`) with `MOUSE_FILTER_IGNORE` on every node; `_input()` never consumes events.
- **Viewport clamping:** Cursor-offset placement with automatic edge-flip and configurable margin (`12 px`).
- **Data-driven catalog:** JSON catalog (`{"schema_version": 1, "entries": {"key": {"title": "...", "body": "..."}}}`) with a built-in `validate_catalog(max_body_chars)` CI linter (`120` chars default).
- **Settings persistence:** `show_tooltips = true` by default, toggleable OFF at runtime (`set_tooltips_enabled(false)`), persisted to JSON.
- **Pluggable visual styling:** `configure_style(panel_style, title_color, body_color, title_font_size, body_font_size)` so each game supplies its own palette and `StyleBox`.

### `coreengine_web_bridge` (`platform/godot/addons/coreengine_web_bridge/`)

HTML5 `JavaScriptBridge` adapter for running Pattern B CoreEngine C++ simulations in-browser via Emscripten WebAssembly:
- **Zero custom Godot engine builds:** Works with the standard Godot 4 Web export template and `JavaScriptBridge.get_interface()`.
- **Zero `JavaScriptBridge.eval()` calls:** Passes JSON strings directly without JS string escaping, preserving quotes, newlines, backslashes, and Unicode.
- **Single-threaded / zero COOP/COEP headers:** Pairs with [`platform/web/CoreEngineWebHost.h`](../platform/web/CoreEngineWebHost.h), [`cmake/CoreEngineWebHost.cmake`](../cmake/CoreEngineWebHost.cmake), and [`platform/web/coreengine_web_host_loader.js`](../platform/web/coreengine_web_host_loader.js) so itch.io HTML5 embeds work without `SharedArrayBuffer`.
- **Headless mock testing:** `CoreWebHostBridge.set_mock_interface(mock)` enables deterministic desktop CI tests. See [`platform/godot/addons/coreengine_web_bridge/README.md`](../platform/godot/addons/coreengine_web_bridge/README.md).

---

## Step-by-Step Setup in a Godot 4 Game

### 1. Mount the addon
Symlink or copy `external/CoreEngine/platform/godot/addons/coreengine_tooltips` into `res://addons/coreengine_tooltips`, then either:
- Enable **CoreEngine Contextual Tooltips** in *Project → Project Settings → Plugins* (registers the `CoreTooltipManager` autoload), or
- Add `CoreTooltipManager="*res://addons/coreengine_tooltips/TooltipManager.gd"` directly under `[autoload]` in `project.godot`.

### 2. Configure paths and theme on startup
In your root scene's `_ready()`:

```gdscript
CoreTooltipManager.configure({
	"settings_path": "user://mygame_settings.json",
	"content_env_var": "MYGAME_CONTENT_DIR",
	"catalog_rel_path": "ui/tooltips.json",
})
CoreTooltipManager.configure_style(
	my_panel_stylebox,
	my_title_color,
	my_body_color,
	14,
	13
)
```

### 3. Author `content/ui/tooltips.json`
Keep copy succinct (1–2 lines, `≤ 120` chars body, exact mechanical rule or numeric effect):

```json
{
  "schema_version": 1,
  "entries": {
    "play_pause": {
      "title": "Play / Pause (Space)",
      "body": "Pauses or resumes deterministic simulation playback without altering run outcomes."
    }
  }
}
```

### 4. Bind UI controls and custom world/canvas hovers
- **Godot `Control` widgets** (idempotent; clears native `tooltip_text` automatically):
  ```gdscript
  CoreTooltipManager.bind_control(play_btn, "play_pause")
  ```
  For labels inside containers, set `label.mouse_filter = Control.MOUSE_FILTER_PASS` (and `MOUSE_FILTER_IGNORE` on non-interactive child bars so hover stays continuous).
- **Custom `_draw()` canvases / world entities** (always guard with `mm.button_mask == 0` so drags never re-arm tooltips):
  ```gdscript
  func _gui_input(event: InputEvent) -> void:
  	if event is InputEventMouseMotion:
  		var mm := event as InputEventMouseMotion
  		if mm.button_mask == 0:
  			CoreTooltipManager.request_tooltip_key("unit_1", "entity_unit", get_global_transform() * mm.position, "HP 80/100")
  ```
- **Settings toggle:** Bind a `CheckButton` to `CoreTooltipManager.show_tooltips` and call `CoreTooltipManager.set_tooltips_enabled(pressed, true)`.

---

## WebAssembly HTML5 Host Bridge (`coreengine_web_bridge`)

Pattern B games (*Riot-Jam*, *Rational Insanity*, *Misspellcasters*, *Sillage*) can ship the exact same C++ `HostSession` to browser/itch.io builds without custom Godot export templates or `SharedArrayBuffer`.

### 1. Register your C++ `HostSession` for WASM
Create a thin web entrypoint (e.g. `src/host/web_main.cpp`) using [`platform/web/CoreEngineWebHost.h`](../platform/web/CoreEngineWebHost.h):

```cpp
#include "platform/web/CoreEngineWebHost.h"
#include "game/HostSession.h"

COREENGINE_REGISTER_JSON_WEB_HOST(MyGame::HostSession)
```

For custom non-Pattern-B host entrypoints, use `COREENGINE_REGISTER_WEB_HOST_FUNCS(InitFn, DispatchFn, ResetFn)`.

### 2. Add the Emscripten target in `CMakeLists.txt`
Include [`cmake/CoreEngineWebHost.cmake`](../cmake/CoreEngineWebHost.cmake). On non-Emscripten desktop builds, `coreengine_add_web_host()` safely logs a status message and returns as a no-op:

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

Build with Emscripten:
```bash
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web --target my_game_web_host --parallel
```

### 3. Configure Godot 4 Web Export `Head Include`
Copy `my_game_web_host.js`, `my_game_web_host.wasm`, and [`platform/web/coreengine_web_host_loader.js`](../platform/web/coreengine_web_host_loader.js) next to your exported Godot `index.html`, then paste the snippet from `CoreWebHostBridge.build_html_head_include("my_game_web_host.js")` into **Project → Export → Web → Html → Head Include**:

```html
<script>
  window.COREENGINE_WEB_HOST_CONFIG = {"dataDir":"/data","globalName":"CoreEngineWebHost","moduleFactoryName":"CoreEngineHostModule"};
</script>
<script src="my_game_web_host.js"></script>
<script src="coreengine_web_host_loader.js"></script>
```

### 4. Wire `CoreWebHostBridge` inside your `RunSessionBridge`
Mount `platform/godot/addons/coreengine_web_bridge` at `res://addons/coreengine_web_bridge` (the plugin does not register a colliding global autoload):

```gdscript
var _web_bridge: CoreWebHostBridge = null

func _ready() -> void:
	if CoreWebHostBridge.is_web_platform():
		_web_bridge = CoreWebHostBridge.new("CoreEngineWebHost")

func send_command(cmd: Dictionary) -> Dictionary:
	if _web_bridge != null:
		return _web_bridge.dispatch_dict(cmd)
	return _send_desktop_stdio(cmd)
```

### 5. itch.io Zero-COOP / Zero-COEP Notes
- `coreengine_add_web_host()` compiles single-threaded WebAssembly (no `-pthread`), so no `SharedArrayBuffer`, `Cross-Origin-Opener-Policy`, or `Cross-Origin-Embedder-Policy` headers are required.
- Keep Godot 4 Web export **Thread Support** disabled to match.
- See [`platform/web/README.md`](../platform/web/README.md) for the full C ABI and JS loader reference.

---

## Headless Verification

Run the standalone CoreEngine Godot and Web bridge test suites from the CoreEngine repo root:

```bash
# Godot 4 headless addon tests
godot --headless --path platform/godot/tests -s res://tooltip_core_test.gd
godot --headless --path platform/godot/tests -s res://web_bridge_test.gd

# Native C++17 Web Host ABI & Node.js JS loader tests (no Emscripten required)
c++ -std=c++17 -Wall -Wextra -Werror -I. platform/web/tests/test_web_host_abi.cpp -o /tmp/test_web_host_abi && /tmp/test_web_host_abi
c++ -std=c++17 -Wall -Wextra -Werror -DCOREENGINE_TEST_FUNCS_MACRO -I. platform/web/tests/test_web_host_abi.cpp -o /tmp/test_web_host_funcs_abi && /tmp/test_web_host_funcs_abi
node platform/web/tests/test_loader.mjs
```

In your game's own headless CI test, call `CoreTooltipManager.validate_catalog(120)` to enforce non-empty titles/bodies and the `120`-character body cap across every entry in `tooltips.json`.
