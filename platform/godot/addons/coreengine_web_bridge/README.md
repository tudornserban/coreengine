# CoreEngine Web Host Bridge (`coreengine_web_bridge`)

Reusable Godot 4 HTML5 addon that connects a Pattern B Godot client to a CoreEngine C++ simulation compiled to single-threaded Emscripten WebAssembly.

- **Zero custom Godot engine builds:** Uses the standard Godot 4 Web export template + `JavaScriptBridge.get_interface()`.
- **Zero `JavaScriptBridge.eval()` calls:** Passes JSON strings directly across `JavaScriptBridge` so quotes, newlines, backslashes, and Unicode never need JS string escaping.
- **Zero `SharedArrayBuffer` / COOP / COEP headers:** Pairs with single-threaded Emscripten builds produced by [`cmake/CoreEngineWebHost.cmake`](../../../../cmake/CoreEngineWebHost.cmake) for out-of-the-box itch.io HTML5 embeds.
- **No forced autoload singleton:** Instantiate `CoreWebHostBridge` inside your game's own `RunSessionBridge` autoload to switch cleanly between desktop stdio and Web WASM transports.

---

## Setup

1. Symlink or copy `platform/godot/addons/coreengine_web_bridge` into `res://addons/coreengine_web_bridge`.
2. Build your C++ WebAssembly host (`my_game_web_host.js` + `my_game_web_host.wasm`) using [`platform/web/CoreEngineWebHost.h`](../../../web/CoreEngineWebHost.h) and [`cmake/CoreEngineWebHost.cmake`](../../../../cmake/CoreEngineWebHost.cmake).
3. Copy `my_game_web_host.js`, `my_game_web_host.wasm`, and [`platform/web/coreengine_web_host_loader.js`](../../../web/coreengine_web_host_loader.js) next to the exported Godot `index.html`.
4. Paste the output of `CoreWebHostBridge.build_html_head_include("my_game_web_host.js")` into **Project → Export → Web → Html → Head Include**:

```html
<script>
  window.COREENGINE_WEB_HOST_CONFIG = {"dataDir":"/data","globalName":"CoreEngineWebHost","moduleFactoryName":"CoreEngineHostModule"};
</script>
<script src="my_game_web_host.js"></script>
<script src="coreengine_web_host_loader.js"></script>
```

5. Wire `CoreWebHostBridge` into your session bridge:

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

---

## itch.io Export Checklist

- In Godot 4 Web export settings, keep **Thread Support** disabled (single-threaded Web export).
- Do **not** enable itch.io `SharedArrayBuffer` / COOP / COEP experimental headers unless another dependency requires them.
- Package `index.html`, Godot `.js`/`.wasm`/`.pck`, `my_game_web_host.js`, `my_game_web_host.wasm`, and `coreengine_web_host_loader.js` together in the root of your upload `.zip`.

---

## Headless Mock Testing

`CoreWebHostBridge` supports deterministic headless testing on desktop without a browser by calling `set_mock_interface(mock)`:

```bash
godot --headless --path platform/godot/tests -s res://web_bridge_test.gd
```

See [`platform/web/README.md`](../../../web/README.md) and [`docs/GODOT_INTEGRATION_GUIDE.md`](../../../../docs/GODOT_INTEGRATION_GUIDE.md) for full end-to-end details.
