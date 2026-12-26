# CoreEngine Contextual Tooltips (`coreengine_tooltips`)

Game-agnostic, non-blocking contextual tooltip addon for **Godot 4.x** projects backed by CoreEngine.

## Features
- **Tuned hover timing:** `400 ms` initial delay, `50 ms` fast sibling transfer within a `200 ms` grace window, immediate (`0 ms`) dismiss on pointer exit, mouse press, or drag.
- **Click-through overlay:** `CanvasLayer` (`layer = 100`) with `MOUSE_FILTER_IGNORE` on every node; never consumes clicks, drags, or canvas/timeline scrubbing.
- **Viewport clamping:** Offsets away from the cursor and flips left/up near viewport edges with a configurable margin.
- **Data-driven catalog:** Loads `{"schema_version": 1, "entries": {"key": {"title": "...", "body": "..."}}}` with a built-in `validate_catalog(max_body_chars)` linter for CI.
- **Settings persistence:** Enabled by default (`show_tooltips = true`), toggleable OFF at runtime, persisted to JSON.
- **Pluggable styling:** Call `configure_style(stylebox, title_color, body_color)` to match any game's visual identity.

## Quick Start

1. Copy or symlink `platform/godot/addons/coreengine_tooltips` into your Godot project's `res://addons/coreengine_tooltips`.
2. Either enable **CoreEngine Contextual Tooltips** in *Project → Project Settings → Plugins* (registers `CoreTooltipManager` autoload), or add `res://addons/coreengine_tooltips/TooltipManager.gd` as an autoload directly.
3. Configure paths and theme in your entry scene's `_ready()`:

```gdscript
CoreTooltipManager.configure({
	"settings_path": "user://mygame_settings.json",
	"content_env_var": "MYGAME_CONTENT_DIR",
	"catalog_rel_path": "ui/tooltips.json",
})
CoreTooltipManager.configure_style(my_card_style, my_title_col, my_body_col)
```

4. Bind UI controls:

```gdscript
CoreTooltipManager.bind_control(play_btn, "play_pause")
```

5. For custom Canvas/World hover hit-testing, guard with `mm.button_mask == 0` so drags never re-arm tooltips:

```gdscript
func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseMotion and (event as InputEventMouseMotion).button_mask == 0:
		CoreTooltipManager.request_tooltip_key("unit_1", "entity_unit", global_mouse_pos, "HP 80/100")
```

See [docs/GODOT_INTEGRATION_GUIDE.md](../../../../docs/GODOT_INTEGRATION_GUIDE.md) for the full integration and CI testing guide.
