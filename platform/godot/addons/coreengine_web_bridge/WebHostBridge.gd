class_name CoreWebHostBridge
extends RefCounted

## Reusable Godot 4 HTML5 bridge to a CoreEngine Emscripten WebAssembly JSON host.
##
## Uses JavaScriptBridge.get_interface() (never JavaScriptBridge.eval()) so quotes,
## newlines, backslashes, and Unicode pass safely between GDScript and C++ WASM.
## Inject a mock host via set_mock_interface() for deterministic headless desktop tests.

var global_name: String = "CoreEngineWebHost"
var _mock_interface: Variant = null


func _init(p_global_name: String = "CoreEngineWebHost") -> void:
	if not p_global_name.is_empty():
		global_name = p_global_name


func set_mock_interface(mock: Variant) -> void:
	_mock_interface = mock


static func is_web_platform() -> bool:
	return OS.has_feature("web")


func _resolve_host() -> Variant:
	if _mock_interface != null:
		return _mock_interface
	if not is_web_platform():
		return null
	return JavaScriptBridge.get_interface(global_name)


func is_ready() -> bool:
	var host: Variant = _resolve_host()
	if host == null:
		return false
	return bool(host.isReady())


func get_error() -> String:
	var host: Variant = _resolve_host()
	if host == null:
		if not is_web_platform():
			return "CoreEngine web host bridge requires Web platform (or a mock interface for headless tests)"
		return "JavaScript host interface '%s' is not available" % global_name
	var err: Variant = host.getError()
	return "" if err == null else str(err)


func dispatch_json(request_json: String) -> String:
	var host: Variant = _resolve_host()
	if host == null:
		return JSON.stringify({"ok": false, "error": get_error()})
	if not bool(host.isReady()):
		var err_msg: String = get_error()
		if err_msg.is_empty():
			err_msg = "CoreEngine web host is not ready"
		return JSON.stringify({"ok": false, "error": err_msg})
	var raw: Variant = host.dispatch(request_json)
	if raw == null:
		return JSON.stringify({"ok": false, "error": "Web host returned null response"})
	return str(raw)


func dispatch_dict(cmd_dict: Dictionary) -> Dictionary:
	var raw: String = dispatch_json(JSON.stringify(cmd_dict))
	var parser := JSON.new()
	var parse_err: int = parser.parse(raw)
	if parse_err != OK or typeof(parser.data) != TYPE_DICTIONARY:
		return {
			"ok": false,
			"error": "Invalid JSON response from web host",
			"raw": raw,
		}
	return parser.data as Dictionary


func reset() -> void:
	var host: Variant = _resolve_host()
	if host != null:
		host.reset()


static func _escape_html_attr(value: String) -> String:
	return value.replace("&", "&amp;").replace("\"", "&quot;").replace("<", "&lt;").replace(">", "&gt;")


static func build_html_head_include(
	host_js_filename: String,
	data_dir: String = "/data",
	loader_js_filename: String = "coreengine_web_host_loader.js",
	module_factory_name: String = "CoreEngineHostModule",
	p_global_name: String = "CoreEngineWebHost"
) -> String:
	var config := {
		"moduleFactoryName": module_factory_name,
		"dataDir": data_dir,
		"globalName": p_global_name,
	}
	var config_json := JSON.stringify(config)
	return (
		"<script>\n"
		+ "  window.COREENGINE_WEB_HOST_CONFIG = " + config_json + ";\n"
		+ "</script>\n"
		+ "<script src=\"" + _escape_html_attr(host_js_filename) + "\"></script>\n"
		+ "<script src=\"" + _escape_html_attr(loader_js_filename) + "\"></script>"
	)
