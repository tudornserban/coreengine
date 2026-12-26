# Godot 4 Contextual Tooltips Addon (`platform/godot/addons/coreengine_tooltips/`)

- **Status:** In Progress
- **Scope:** Platform adapter (`platform/godot/`) + integration documentation (`docs/GODOT_INTEGRATION_GUIDE.md`, `README.md`, `docs/GAME_SEEDS_INTEGRATION.md`, `docs/CHANGELOG.md`). Zero changes to `core/*` or `ffi/*`.

## Goals
Provide a reusable, game-agnostic Godot 4.x contextual tooltip system for all CoreEngine-backed Godot games (Rational Insanity, Misspellcasters, Sillage, Riot-Jam, etc.) with zero game-specific styling or copy hardcoded.

## Design
1. **Addon Package (`platform/godot/addons/coreengine_tooltips/`):**
   - `plugin.cfg` & `plugin.gd`: Standard Godot 4 `EditorPlugin` registering the `CoreTooltipManager` autoload (or usable directly as a standalone autoload script without enabling the editor plugin).
   - `TooltipManager.gd`:
     - Timing state machine: configurable `initial_delay_sec` (`0.40 s` default), `sibling_delay_sec` (`0.05 s`), `sibling_grace_sec` (`0.20 s`), immediate (`0 s`) dismiss on exit, mouse click, or drag.
     - Non-blocking click-through `CanvasLayer` (`layer = 100`, `MOUSE_FILTER_IGNORE` on all nodes; `_input()` never consumes events).
     - Viewport clamping & cursor-offset (`compute_clamped_pos()`): flips left/up near viewport edges with configurable margin (`12 px`).
     - Pluggable theming: `configure_style(panel_style: StyleBox, title_color: Color, body_color: Color, title_font_size: int = 14, body_font_size: int = 13)` with clean high-contrast defaults.
     - Pluggable paths: `configure(opts: Dictionary)` supporting `settings_path`, `catalog_paths`, `content_env_var`, `max_body_chars` (`120` default), `max_width` (`320` default).
     - `show_tooltips` default ON (`true`), persisted in JSON at `settings_path`, emitting `settings_changed(enabled: bool)`.
     - Idempotent `bind_control(ctrl: Control, key: String, dynamic_fn: Callable = Callable())` that clears native `tooltip_text` and cleans up on `tree_exiting`.
     - `validate_catalog(max_body_chars: int = 120) -> Array[String]` helper so every consumer game can lint its own `tooltips.json` in CI.
   - `README.md`: Quick-start setup & API reference.
2. **Standalone Headless Test Harness (`platform/godot/tests/`):**
   - `project.godot` + `tooltip_core_test.gd` runnable via `godot --headless --path platform/godot/tests -s res://tooltip_core_test.gd` verifying timing, sibling transfer, hard dismiss, settings persistence, viewport clamping, style injection, and catalog linter.
3. **Documentation Updates:**
   - `docs/GODOT_INTEGRATION_GUIDE.md`: Full integration guide for Godot 4 projects (mounting `coreengine_tooltips`, styling, `tooltips.json` schema, UI/world hover wiring, and headless CI testing).
   - `README.md`, `docs/GAME_SEEDS_INTEGRATION.md`, `docs/CHANGELOG.md`: Link and document `platform/godot/`.
   - Refresh `docs/strategic/_index/manifest.json` via `python3 scripts/workflow.py kb-index`.

## Verification Gates
- `godot --headless --path platform/godot/tests -s res://tooltip_core_test.gd` exits 0 and prints `OK`.
- `./scripts/check-module-deps.sh` & `python3 scripts/test_check_module_deps.py` pass.
- `./scripts/check_docs_links.py` & `python3 scripts/test_check_docs_links.py` pass.
- `ctest --test-dir build --output-on-failure` passes (existing C++ engine tests untouched & green).
- Isolated `reviewer` audit returns `PASS` before advancing to `FEATURE_READY`.
