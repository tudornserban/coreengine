extends SceneTree

# Standalone headless test suite for CoreEngine's Godot 4 contextual tooltips addon.
# Run from CoreEngine repo root:
#   godot --headless --path platform/godot/tests -s res://tooltip_core_test.gd

const TooltipManagerScript = preload("res://../addons/coreengine_tooltips/TooltipManager.gd")


func _fail(msg: String) -> void:
	printerr("FAIL: ", msg)
	quit(1)


func _assert(cond: bool, msg: String) -> void:
	if not cond:
		_fail(msg)


func _init() -> void:
	var tm: Node = TooltipManagerScript.new()
	var tmp_dir := OS.get_temp_dir()
	var pid := OS.get_process_id()
	var tmp_settings := tmp_dir.path_join("ce_tooltip_settings_%d.json" % pid)
	var tmp_catalog := tmp_dir.path_join("ce_tooltip_catalog_%d.json" % pid)
	if FileAccess.file_exists(tmp_settings):
		DirAccess.remove_absolute(tmp_settings)

	# Write a temporary catalog fixture
	var sample_catalog := {
		"schema_version": 1,
		"entries": {
			"btn_a": {"title": "Action A", "body": "Triggers action A immediately with 0 cooldown."},
			"btn_b": {"title": "Action B", "body": "Triggers action B on the selected unit."},
			"btn_c": {"title": "Action C", "body": "Toggles tactical grid overlay."},
		}
	}
	var cf := FileAccess.open(tmp_catalog, FileAccess.WRITE)
	_assert(cf != null, "Failed to create temporary catalog fixture")
	cf.store_string(JSON.stringify(sample_catalog, "  "))
	cf.close()

	# 1. Configure paths, default ON, catalog load & linter
	tm.configure({
		"settings_path": tmp_settings,
		"catalog_path": tmp_catalog,
	})
	_assert(tm.show_tooltips == true, "Expected show_tooltips default ON")
	_assert(tm.catalog.size() == 3, "Expected 3 catalog entries")
	var lint_errs: Array[String] = tm.validate_catalog(120)
	_assert(lint_errs.is_empty(), "Expected 0 lint errors, got: %s" % str(lint_errs))

	# Verify linter catches oversized body (> 120 chars)
	tm.catalog["too_long"] = {"title": "Long", "body": "x".repeat(121)}
	var over_errs: Array[String] = tm.validate_catalog(120)
	_assert(over_errs.size() == 1, "Expected linter to flag body > 120 chars")
	tm.catalog.erase("too_long")

	# 2. Style injection works safely before _ready()
	var custom_sb := StyleBoxFlat.new()
	custom_sb.bg_color = Color("#202020")
	tm.configure_style(custom_sb, Color("#FFFFFF"), Color("#CCCCCC"), 15, 12)

	# 3. 400 ms initial hover delay
	tm.request_tooltip_key("a", "btn_a", Vector2(300, 300))
	tm.advance_time(0.35)
	_assert(not tm.is_tooltip_visible(), "Tooltip appeared before 400 ms delay")
	tm.advance_time(0.06)
	_assert(tm.is_tooltip_visible(), "Tooltip did not appear after 410 ms")
	_assert(tm.get_active_target_id() == "a", "Expected active target 'a'")

	# 4. Immediate dismiss on exit + fast sibling transfer (50 ms <= 100 ms) within 200 ms grace
	tm.on_target_exited("a")
	_assert(not tm.is_tooltip_visible(), "Expected immediate dismiss on exit")
	tm.advance_time(0.10)
	tm.request_tooltip_key("b", "btn_b", Vector2(340, 300))
	tm.advance_time(0.06)
	_assert(tm.is_tooltip_visible(), "Expected sibling transfer within 60 ms during grace")
	_assert(tm.get_active_target_id() == "b", "Expected active target 'b'")

	# 5. Grace window expiry restores full 400 ms delay
	tm.on_target_exited("b")
	tm.advance_time(0.25)
	tm.request_tooltip_key("c", "btn_c", Vector2(380, 300))
	tm.advance_time(0.20)
	_assert(not tm.is_tooltip_visible(), "Expected full 400 ms delay after grace expired")
	tm.advance_time(0.25)
	_assert(tm.is_tooltip_visible(), "Expected tooltip visible after 450 ms")

	# 6. Hard dismiss clears active tooltip and grace window
	tm.dismiss_hard()
	_assert(not tm.is_tooltip_visible(), "Hard dismiss must hide immediately")
	tm.request_tooltip_key("a2", "btn_a", Vector2(380, 340))
	tm.advance_time(0.10)
	_assert(not tm.is_tooltip_visible(), "Hard dismiss must reset grace window")
	tm.advance_time(0.35)
	_assert(tm.is_tooltip_visible(), "Expected tooltip after 450 ms post hard-dismiss")

	# 7. Settings toggle OFF hides immediately and persists across sessions
	tm.set_tooltips_enabled(false, true)
	_assert(not tm.is_tooltip_visible(), "Disabling tooltips must hide active tooltip immediately")
	tm.request_tooltip_key("a3", "btn_a", Vector2(380, 380))
	tm.advance_time(1.0)
	_assert(not tm.is_tooltip_visible(), "Disabled tooltips must stay hidden")

	var tm2: Node = TooltipManagerScript.new()
	tm2.configure({"settings_path": tmp_settings})
	_assert(tm2.show_tooltips == false, "Disabled setting must persist across reload")
	tm2.set_tooltips_enabled(true, true)
	tm2.free()

	var tm3: Node = TooltipManagerScript.new()
	tm3.configure({"settings_path": tmp_settings})
	_assert(tm3.show_tooltips == true, "Re-enabled setting must persist across reload")
	tm3.free()

	# 8. Viewport clamping checks (1280x720)
	var vp := Vector2(1280.0, 720.0)
	var psz := Vector2(280.0, 72.0)

	var p_mid := TooltipManagerScript.compute_clamped_pos(Vector2(400, 300), psz, vp)
	_assert(p_mid.x > 400.0 and p_mid.y > 300.0, "Center tooltip should offset right/down")

	var p_right := TooltipManagerScript.compute_clamped_pos(Vector2(1260, 300), psz, vp)
	_assert(p_right.x + psz.x <= vp.x - 12.0 + 0.01 and p_right.x < 1260.0, "Right-edge flip/clamp failed")

	var p_bottom := TooltipManagerScript.compute_clamped_pos(Vector2(400, 705), psz, vp)
	_assert(p_bottom.y + psz.y <= vp.y - 12.0 + 0.01 and p_bottom.y < 705.0, "Bottom-edge flip/clamp failed")

	var p_corner := TooltipManagerScript.compute_clamped_pos(Vector2(1275, 715), psz, vp)
	_assert(p_corner.x >= 12.0 and p_corner.x + psz.x <= vp.x - 12.0 + 0.01, "Bottom-right X clamp failed")
	_assert(p_corner.y >= 12.0 and p_corner.y + psz.y <= vp.y - 12.0 + 0.01, "Bottom-right Y clamp failed")

	var p_tl := TooltipManagerScript.compute_clamped_pos(Vector2(0, 0), psz, vp)
	_assert(p_tl.x >= 12.0 and p_tl.y >= 12.0, "Top-left clamp failed")

	if FileAccess.file_exists(tmp_settings):
		DirAccess.remove_absolute(tmp_settings)
	if FileAccess.file_exists(tmp_catalog):
		DirAccess.remove_absolute(tmp_catalog)

	tm.free()
	print("OK: CoreEngine platform/godot/addons/coreengine_tooltips tests passed")
	quit(0)
