extends SceneTree

# Standalone headless test suite for CoreEngine's Godot 4 Web Host Bridge addon.
# Run from CoreEngine repo root:
#   godot --headless --path platform/godot/tests -s res://web_bridge_test.gd

const WebHostBridgeScript = preload("res://../addons/coreengine_web_bridge/WebHostBridge.gd")


class MockJsHost:
	extends RefCounted

	var ready: bool = false
	var error: String = ""
	var last_request: String = ""
	var reset_calls: int = 0
	var next_raw_response: Variant = null
	var use_custom_raw: bool = false

	func isReady() -> bool:
		return ready

	func getError() -> String:
		return error

	func dispatch(request_json: String) -> Variant:
		last_request = request_json
		if use_custom_raw:
			return next_raw_response
		var parsed: Variant = JSON.parse_string(request_json)
		return JSON.stringify({"ok": true, "echo": parsed})

	func reset() -> void:
		reset_calls += 1
		ready = false


func _fail(msg: String) -> void:
	printerr("FAIL: ", msg)
	quit(1)


func _assert(cond: bool, msg: String) -> void:
	if not cond:
		_fail(msg)


func _init() -> void:
	# 1. Desktop fallback behavior (no mock interface)
	_assert(WebHostBridgeScript.is_web_platform() == false, "Expected is_web_platform() == false on desktop headless runner")
	var bridge = WebHostBridgeScript.new("CoreEngineWebHost")
	_assert(bridge.is_ready() == false, "Expected is_ready() == false without mock on desktop")
	_assert(not bridge.get_error().is_empty(), "Expected diagnostic error when host interface unavailable")

	var unavail_dict: Dictionary = bridge.dispatch_dict({"cmd": "ping"})
	_assert(unavail_dict.get("ok", true) == false, "Expected ok=false when host unavailable")
	_assert(not String(unavail_dict.get("error", "")).is_empty(), "Expected non-empty error when host unavailable")

	# 2. Mock JS interface: unready state propagates error
	var mock := MockJsHost.new()
	mock.ready = false
	mock.error = "Loading WASM module..."
	bridge.set_mock_interface(mock)
	_assert(bridge.is_ready() == false, "Expected is_ready() == false when mock is unready")
	_assert(bridge.get_error() == "Loading WASM module...", "Expected mock error propagation")

	var unready_dict: Dictionary = bridge.dispatch_dict({"cmd": "ping"})
	_assert(unready_dict.get("ok", true) == false, "Expected ok=false when mock is unready")
	_assert(unready_dict.get("error", "") == "Loading WASM module...", "Expected unready error from mock")

	# 3. Ready state: dispatch_json and dispatch_dict round-trip with quotes, newlines, backslashes, Unicode
	mock.ready = true
	mock.error = ""
	_assert(bridge.is_ready() == true, "Expected is_ready() == true when mock is ready")
	_assert(bridge.get_error() == "", "Expected empty error when healthy")

	var tricky_text := "Quote \"here\" \\ backslash\nLine 2 — café 日本語"
	var cmd := {"cmd": "cast", "note": tricky_text, "step": 7}
	var resp_dict: Dictionary = bridge.dispatch_dict(cmd)
	_assert(resp_dict.get("ok", false) == true, "Expected ok=true on valid dispatch_dict")
	var echoed: Dictionary = resp_dict.get("echo", {})
	_assert(echoed.get("cmd", "") == "cast", "Expected echoed cmd")
	_assert(echoed.get("note", "") == tricky_text, "Expected exact preservation of quotes/newlines/backslashes/Unicode")
	_assert(int(echoed.get("step", 0)) == 7, "Expected preserved integer field")

	var raw_json_resp: String = bridge.dispatch_json("{\"cmd\":\"raw_ping\"}")
	var raw_parsed: Variant = JSON.parse_string(raw_json_resp)
	_assert(typeof(raw_parsed) == TYPE_DICTIONARY and (raw_parsed as Dictionary).get("ok", false) == true,
		"Expected valid JSON passthrough from dispatch_json")

	# 4. Fault handling: malformed JSON response
	mock.use_custom_raw = true
	mock.next_raw_response = "<<<not valid json>>>"
	var bad_json_dict: Dictionary = bridge.dispatch_dict({"cmd": "bad_json"})
	_assert(bad_json_dict.get("ok", true) == false, "Expected ok=false for malformed JSON response")
	_assert(bad_json_dict.get("raw", "") == "<<<not valid json>>>", "Expected raw payload preserved on parse failure")

	# 5. Fault handling: non-Dictionary JSON response (e.g. JSON array)
	mock.next_raw_response = "[1, 2, 3]"
	var array_json_dict: Dictionary = bridge.dispatch_dict({"cmd": "array_json"})
	_assert(array_json_dict.get("ok", true) == false, "Expected ok=false for non-Dictionary JSON response")
	_assert(array_json_dict.get("raw", "") == "[1, 2, 3]", "Expected raw array payload preserved")

	# 6. Fault handling: null response from host.dispatch()
	mock.next_raw_response = null
	var null_resp_str: String = bridge.dispatch_json("{\"cmd\":\"null_resp\"}")
	var null_parsed: Variant = JSON.parse_string(null_resp_str)
	_assert(typeof(null_parsed) == TYPE_DICTIONARY and (null_parsed as Dictionary).get("ok", true) == false,
		"Expected JSON error wrapper when host.dispatch returns null")
	_assert(String((null_parsed as Dictionary).get("error", "")).contains("null"),
		"Expected null response diagnostic message")

	# 7. reset() forwarding
	mock.use_custom_raw = false
	bridge.reset()
	_assert(mock.reset_calls == 1, "Expected reset() to forward to mock host")
	_assert(bridge.is_ready() == false, "Expected bridge not ready after reset()")

	# Clearing mock restores desktop fallback cleanly
	bridge.set_mock_interface(null)
	_assert(bridge.is_ready() == false, "Expected desktop fallback after clearing mock")

	# 8. build_html_head_include() output verification
	var head_html: String = WebHostBridgeScript.build_html_head_include(
		"riot_jam_web_host.js",
		"/data",
		"coreengine_web_host_loader.js",
		"RiotJamHostModule",
		"CoreEngineWebHost"
	)
	_assert(head_html.contains("window.COREENGINE_WEB_HOST_CONFIG"), "Expected COREENGINE_WEB_HOST_CONFIG assignment")
	_assert(head_html.contains("RiotJamHostModule"), "Expected moduleFactoryName in Head Include")
	_assert(head_html.contains("\"/data\""), "Expected dataDir in Head Include")
	_assert(head_html.contains("<script src=\"riot_jam_web_host.js\"></script>"), "Expected host_js script tag")
	_assert(head_html.contains("<script src=\"coreengine_web_host_loader.js\"></script>"), "Expected loader_js script tag")
	_assert(head_html.find("riot_jam_web_host.js") < head_html.find("coreengine_web_host_loader.js"),
		"Expected host JS to load before coreengine_web_host_loader.js")

	print("OK: CoreEngine platform/godot/addons/coreengine_web_bridge tests passed")
	quit(0)
