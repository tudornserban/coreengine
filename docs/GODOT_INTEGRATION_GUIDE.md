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

## Headless Verification

Run the standalone CoreEngine Godot tooltip test suite from the CoreEngine repo root:

```bash
godot --headless --path platform/godot/tests -s res://tooltip_core_test.gd
```

In your game's own headless CI test, call `CoreTooltipManager.validate_catalog(120)` to enforce non-empty titles/bodies and the `120`-character body cap across every entry in `tooltips.json`.
