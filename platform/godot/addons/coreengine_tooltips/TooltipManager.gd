extends Node

## Reusable non-blocking contextual tooltip manager for Godot 4.x games.
##
## Features:
## - Configurable initial hover delay (default 400 ms), fast sibling transfer
##   (default 50 ms within a 200 ms grace window), and immediate dismiss on exit,
##   mouse click, or drag.
## - Strictly click-through CanvasLayer overlay (MOUSE_FILTER_IGNORE on all nodes).
## - Cursor-offset placement with automatic edge-flip and viewport clamping.
## - Data-driven JSON catalog loader (`{"entries": {"key": {"title": "...", "body": "..."}}}`).
## - Default-ON `show_tooltips` toggle with JSON settings persistence.
## - Injectable theme/StyleBox so each game supplies its own visual identity.

signal settings_changed(show_tooltips: bool)

var initial_delay_sec: float = 0.40
var sibling_delay_sec: float = 0.05
var sibling_grace_sec: float = 0.20
var cursor_offset: Vector2 = Vector2(16.0, 18.0)
var viewport_margin: float = 12.0
var max_tooltip_width: float = 320.0
var overlay_layer: int = 100

var show_tooltips: bool = true
var settings_path: String = "user://coreengine_tooltip_settings.json"
var content_env_var: String = ""
var catalog_rel_path: String = "ui/tooltips.json"
var catalog_paths: Array[String] = []
var catalog: Dictionary = {}

var _panel_style: StyleBox = null
var _title_color: Color = Color("#F0C35F")
var _body_color: Color = Color("#EBE4D4")
var _title_font_size: int = 14
var _body_font_size: int = 13

var _layer: CanvasLayer = null
var _panel: PanelContainer = null
var _title_lbl: Label = null
var _body_lbl: Label = null

var _active_target_id: String = ""
var _pending_target_id: String = ""
var _pending_title: String = ""
var _pending_body: String = ""
var _pending_pos: Vector2 = Vector2.ZERO
var _delay_remaining: float = 0.0
var _grace_remaining: float = 0.0
var _visible: bool = false
var _bound_targets: Dictionary = {}


func _ready() -> void:
	load_settings()
	if not catalog_paths.is_empty() or content_env_var != "":
		load_catalog()
	_build_overlay()


## Configure paths, timing, and layout in one call (typically from your game's Main._ready()).
func configure(opts: Dictionary) -> void:
	if opts.has("initial_delay_sec"):
		initial_delay_sec = maxf(0.0, float(opts["initial_delay_sec"]))
	if opts.has("sibling_delay_sec"):
		sibling_delay_sec = maxf(0.0, float(opts["sibling_delay_sec"]))
	if opts.has("sibling_grace_sec"):
		sibling_grace_sec = maxf(0.0, float(opts["sibling_grace_sec"]))
	if opts.has("cursor_offset") and opts["cursor_offset"] is Vector2:
		cursor_offset = opts["cursor_offset"]
	if opts.has("viewport_margin"):
		viewport_margin = maxf(0.0, float(opts["viewport_margin"]))
	if opts.has("max_tooltip_width"):
		max_tooltip_width = maxf(140.0, float(opts["max_tooltip_width"]))
	elif opts.has("max_width"):
		max_tooltip_width = maxf(140.0, float(opts["max_width"]))
	if opts.has("overlay_layer"):
		overlay_layer = int(opts["overlay_layer"])
		if _layer != null:
			_layer.layer = overlay_layer
	if opts.has("content_env_var"):
		content_env_var = str(opts["content_env_var"])
	if opts.has("catalog_rel_path"):
		catalog_rel_path = str(opts["catalog_rel_path"])
	if opts.has("catalog_paths") and opts["catalog_paths"] is Array:
		catalog_paths.clear()
		for p in opts["catalog_paths"]:
			catalog_paths.append(str(p))
	if opts.has("settings_path"):
		settings_path = str(opts["settings_path"])
		load_settings()
	if opts.has("catalog_path"):
		load_catalog(str(opts["catalog_path"]))
	elif opts.has("catalog_paths") or opts.has("content_env_var"):
		load_catalog()


## Inject a game-specific StyleBox and label colors/sizes. Safe to call before or after _ready().
func configure_style(
	panel_style: StyleBox,
	title_color: Color,
	body_color: Color,
	title_font_size: int = 14,
	body_font_size: int = 13
) -> void:
	_panel_style = panel_style
	_title_color = title_color
	_body_color = body_color
	_title_font_size = title_font_size
	_body_font_size = body_font_size
	_apply_style_to_nodes()


func _make_default_style() -> StyleBoxFlat:
	var sb := StyleBoxFlat.new()
	sb.bg_color = Color("#121318")
	sb.border_color = Color("#B8934A")
	sb.border_width_left = 1
	sb.border_width_right = 1
	sb.border_width_top = 1
	sb.border_width_bottom = 2
	sb.set_corner_radius_all(5)
	sb.content_margin_left = 10
	sb.content_margin_right = 10
	sb.content_margin_top = 8
	sb.content_margin_bottom = 8
	sb.shadow_color = Color(0.0, 0.0, 0.0, 0.55)
	sb.shadow_size = 6
	sb.shadow_offset = Vector2(0, 3)
	return sb


func _build_overlay() -> void:
	if _layer != null:
		return
	_layer = CanvasLayer.new()
	_layer.layer = overlay_layer
	add_child(_layer)

	_panel = PanelContainer.new()
	_panel.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_panel.visible = false
	_panel.z_index = 100
	_panel.custom_minimum_size = Vector2(180.0, 0.0)
	_layer.add_child(_panel)

	var vbox := VBoxContainer.new()
	vbox.mouse_filter = Control.MOUSE_FILTER_IGNORE
	vbox.add_theme_constant_override("separation", 3)
	_panel.add_child(vbox)

	_title_lbl = Label.new()
	_title_lbl.mouse_filter = Control.MOUSE_FILTER_IGNORE
	vbox.add_child(_title_lbl)

	_body_lbl = Label.new()
	_body_lbl.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_body_lbl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_body_lbl.custom_minimum_size = Vector2(220.0, 0.0)
	vbox.add_child(_body_lbl)

	_apply_style_to_nodes()


func _apply_style_to_nodes() -> void:
	if _panel == null:
		return
	var st: StyleBox = _panel_style if _panel_style != null else _make_default_style()
	_panel.add_theme_stylebox_override("panel", st)
	_title_lbl.add_theme_font_size_override("font_size", _title_font_size)
	_title_lbl.add_theme_color_override("font_color", _title_color)
	_body_lbl.add_theme_font_size_override("font_size", _body_font_size)
	_body_lbl.add_theme_color_override("font_color", _body_color)


func resolve_catalog_path() -> String:
	if content_env_var != "":
		var env_dir: String = OS.get_environment(content_env_var).strip_edges()
		if env_dir != "":
			var env_file := env_dir.path_join(catalog_rel_path)
			if FileAccess.file_exists(env_file):
				return env_file
	for cand in catalog_paths:
		if FileAccess.file_exists(cand):
			return cand
	var project_dir: String = ProjectSettings.globalize_path("res://").simplify_path()
	var repo_root: String = project_dir.path_join("../..").simplify_path()
	var fallbacks: Array[String] = [
		project_dir.path_join("content").path_join(catalog_rel_path),
		project_dir.path_join("../content").simplify_path().path_join(catalog_rel_path),
		repo_root.path_join("content").path_join(catalog_rel_path),
	]
	for fb in fallbacks:
		if FileAccess.file_exists(fb):
			return fb
	return fallbacks[0]


func load_catalog(explicit_path: String = "") -> bool:
	var path := explicit_path if explicit_path != "" else resolve_catalog_path()
	if path == "" or not FileAccess.file_exists(path):
		catalog = {}
		return false
	var f := FileAccess.open(path, FileAccess.READ)
	if f == null:
		catalog = {}
		return false
	var parsed: Variant = JSON.parse_string(f.get_as_text())
	f.close()
	if typeof(parsed) != TYPE_DICTIONARY:
		catalog = {}
		return false
	var entries: Variant = (parsed as Dictionary).get("entries", {})
	if typeof(entries) != TYPE_DICTIONARY:
		catalog = {}
		return false
	catalog = entries as Dictionary
	return true


## Lint the currently loaded catalog. Returns an empty array when every entry is valid.
func validate_catalog(max_body_chars: int = 120) -> Array[String]:
	var errors: Array[String] = []
	if catalog.is_empty():
		errors.append("Tooltip catalog is empty.")
		return errors
	for k in catalog:
		var entry: Variant = catalog[k]
		if typeof(entry) != TYPE_DICTIONARY:
			errors.append("Key '%s' is not a dictionary." % str(k))
			continue
		var d: Dictionary = entry
		var title := str(d.get("title", "")).strip_edges()
		var body := str(d.get("body", "")).strip_edges()
		if title == "":
			errors.append("Key '%s' has empty title." % str(k))
		if body == "":
			errors.append("Key '%s' has empty body." % str(k))
		elif max_body_chars > 0 and body.length() > max_body_chars:
			errors.append("Key '%s' body exceeds %d chars (%d)." % [str(k), max_body_chars, body.length()])
	return errors


func load_settings(explicit_path: String = "") -> void:
	var path := explicit_path if explicit_path != "" else settings_path
	show_tooltips = true
	if path == "" or not FileAccess.file_exists(path):
		return
	var f := FileAccess.open(path, FileAccess.READ)
	if f == null:
		return
	var parsed: Variant = JSON.parse_string(f.get_as_text())
	f.close()
	if typeof(parsed) == TYPE_DICTIONARY:
		var d: Dictionary = parsed
		if d.has("show_tooltips"):
			show_tooltips = bool(d["show_tooltips"])


func save_settings(explicit_path: String = "") -> bool:
	var path := explicit_path if explicit_path != "" else settings_path
	if path == "":
		return false
	var payload := {"show_tooltips": show_tooltips}
	var f := FileAccess.open(path, FileAccess.WRITE)
	if f == null:
		return false
	f.store_string(JSON.stringify(payload, "  ") + "\n")
	f.close()
	return true


func set_tooltips_enabled(enabled: bool, persist: bool = true) -> void:
	show_tooltips = enabled
	if not show_tooltips:
		dismiss_hard()
	if persist:
		save_settings()
	settings_changed.emit(show_tooltips)


func get_entry(key: String) -> Dictionary:
	if catalog.has(key) and typeof(catalog[key]) == TYPE_DICTIONARY:
		return catalog[key] as Dictionary
	return {}


## Idempotently bind a Godot Control to a catalog tooltip key (clears native OS tooltip_text).
func bind_control(ctrl: Control, key: String, dynamic_fn: Callable = Callable()) -> void:
	if ctrl == null:
		return
	ctrl.tooltip_text = ""
	var tid := "ctrl_%d" % ctrl.get_instance_id()
	if _bound_targets.has(tid):
		_bound_targets[tid] = {"key": key, "dynamic_fn": dynamic_fn}
		return
	_bound_targets[tid] = {"key": key, "dynamic_fn": dynamic_fn}
	ctrl.mouse_entered.connect(func():
		var info: Dictionary = _bound_targets.get(tid, {})
		var k := str(info.get("key", key))
		var fn: Callable = info.get("dynamic_fn", Callable())
		var extra := str(fn.call()) if fn.is_valid() else ""
		var mpos := ctrl.get_viewport().get_mouse_position() if ctrl.get_viewport() != null else Vector2.ZERO
		request_tooltip_key(tid, k, mpos, extra)
	)
	ctrl.mouse_exited.connect(func():
		on_target_exited(tid)
	)
	ctrl.tree_exiting.connect(func():
		_bound_targets.erase(tid)
		if _active_target_id == tid or _pending_target_id == tid:
			dismiss_hard()
	)


func request_tooltip_key(target_id: String, key: String, screen_pos: Vector2, dynamic_detail: String = "") -> void:
	var entry := get_entry(key)
	var title := str(entry.get("title", ""))
	var body := str(entry.get("body", ""))
	if dynamic_detail != "":
		body = dynamic_detail if body == "" else "%s\n%s" % [dynamic_detail, body]
	if title == "" and body == "":
		return
	request_tooltip(target_id, title, body, screen_pos)


func request_tooltip(target_id: String, title: String, body: String, screen_pos: Vector2) -> void:
	if not show_tooltips:
		dismiss_hard()
		return
	if target_id == "":
		on_target_exited(_active_target_id if _active_target_id != "" else _pending_target_id)
		return

	_pending_pos = screen_pos

	if _visible and _active_target_id == target_id:
		_pending_title = title
		_pending_body = body
		_apply_content_and_position(title, body, screen_pos)
		return

	if _pending_target_id == target_id and _delay_remaining > 0.0:
		_pending_title = title
		_pending_body = body
		return

	var fast_transfer := _visible or (_grace_remaining > 0.0)
	_pending_target_id = target_id
	_pending_title = title
	_pending_body = body
	_delay_remaining = sibling_delay_sec if fast_transfer else initial_delay_sec
	if _visible:
		_set_panel_visible(false)
		_active_target_id = ""
		_grace_remaining = sibling_grace_sec


func on_target_exited(target_id: String) -> void:
	if target_id == "":
		return
	if _visible and _active_target_id == target_id:
		_set_panel_visible(false)
		_active_target_id = ""
		_grace_remaining = sibling_grace_sec
	if _pending_target_id == target_id:
		_pending_target_id = ""
		_delay_remaining = 0.0


func dismiss_hard() -> void:
	_set_panel_visible(false)
	_active_target_id = ""
	_pending_target_id = ""
	_delay_remaining = 0.0
	_grace_remaining = 0.0


func is_tooltip_visible() -> bool:
	return _visible


func get_active_target_id() -> String:
	return _active_target_id


func get_current_title() -> String:
	return _title_lbl.text if _title_lbl != null else _pending_title


func get_current_body() -> String:
	return _body_lbl.text if _body_lbl != null else _pending_body


func _process(delta: float) -> void:
	advance_time(delta)


func advance_time(delta: float) -> void:
	if delta <= 0.0:
		return
	if not show_tooltips:
		if _visible or _pending_target_id != "":
			dismiss_hard()
		return

	if _grace_remaining > 0.0 and not _visible:
		_grace_remaining = maxf(0.0, _grace_remaining - delta)

	if _pending_target_id != "":
		_delay_remaining = maxf(0.0, _delay_remaining - delta)
		if _delay_remaining <= 0.0:
			_active_target_id = _pending_target_id
			_pending_target_id = ""
			_grace_remaining = sibling_grace_sec
			_set_panel_visible(true)
			_apply_content_and_position(_pending_title, _pending_body, _pending_pos)


func _input(event: InputEvent) -> void:
	if event is InputEventMouseButton:
		var mb := event as InputEventMouseButton
		if mb.pressed:
			dismiss_hard()
	elif event is InputEventMouseMotion:
		var mm := event as InputEventMouseMotion
		if mm.button_mask != 0:
			dismiss_hard()
			return
		_pending_pos = mm.position
		if _visible:
			_position_panel(mm.position)


func _set_panel_visible(vis: bool) -> void:
	_visible = vis
	if _panel != null:
		_panel.visible = vis


func _apply_content_and_position(title: String, body: String, screen_pos: Vector2) -> void:
	if _panel == null:
		return
	_title_lbl.text = title
	_title_lbl.visible = title != ""
	_body_lbl.text = body
	_body_lbl.visible = body != ""
	var desired_w := minf(max_tooltip_width, maxf(180.0, float(maxi(title.length(), body.length())) * 7.2 + 28.0))
	_body_lbl.custom_minimum_size = Vector2(desired_w - 20.0, 0.0)
	_panel.reset_size()
	_position_panel(screen_pos)


func _position_panel(cursor_pos: Vector2) -> void:
	if _panel == null:
		return
	var vp := get_viewport()
	var vp_size := vp.get_visible_rect().size if vp != null else Vector2(1280.0, 720.0)
	var psize := _panel.get_combined_minimum_size()
	if _panel.size.x > psize.x:
		psize.x = _panel.size.x
	if _panel.size.y > psize.y:
		psize.y = _panel.size.y
	_panel.position = compute_clamped_pos(cursor_pos, psize, vp_size, cursor_offset, viewport_margin)


static func compute_clamped_pos(
	cursor_pos: Vector2,
	panel_size: Vector2,
	viewport_size: Vector2,
	offset: Vector2 = Vector2(16.0, 18.0),
	margin: float = 12.0
) -> Vector2:
	var x := cursor_pos.x + offset.x
	var y := cursor_pos.y + offset.y

	if x + panel_size.x > viewport_size.x - margin:
		x = cursor_pos.x - panel_size.x - offset.x
	if y + panel_size.y > viewport_size.y - margin:
		y = cursor_pos.y - panel_size.y - 14.0

	var max_x := maxf(margin, viewport_size.x - panel_size.x - margin)
	var max_y := maxf(margin, viewport_size.y - panel_size.y - margin)
	x = clampf(x, margin, max_x)
	y = clampf(y, margin, max_y)
	return Vector2(x, y)
