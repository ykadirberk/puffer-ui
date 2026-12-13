# AGENTS.md

## Layout & structure
- Single header (`include/pufferui/pufferui.h`) + `include/pufferui/impl/*.inl` slices + single TU (`src/pufferui_impl.cpp`). Edit the owning `.inl` slice; `tools/amalgamate.ps1` rebuilds the single header.
- Naming: `lower_snake_case` for types/functions/variables; `UPPER_SNAKE_CASE` for macros/constants/enumerators.
- Pure rect-cutting: prefer `cut_top/bottom/left/right`, `pad`, `column`/`row`, `track_row`/`track_column`, and `auto_fit_grid` over manual coordinate math. Derive control heights/gaps from the theme (`u.control_h()`, `u.spacing()`, `u.text_size()`).

## Identity & API design
- Identity is always explicit (`_id`, `id_child`, `u.local`, `u.auto_id`). Never derive widget IDs from labels. Scope loops and reusable sub-parts with `u.scope(key)`.
- New multi-parameter APIs take a designated-initializer options/props struct (never grow positional parameter lists).
- Reusable widgets live in `namespace pui::comp`: free function `(ui&, rect, ..., const <name>_props&)`, result struct with `explicit operator bool()`, theme slot + `const <name>_style *style = nullptr` (copy-edit-pass; no per-component override structs). Add new theme slots to `theme_lerp` and its test. Start clickable components with `detail::widget_activate` for keyboard + cursor + disabled handling.

## Drawing & interaction judgment
- Draw styled borders with `detail::rounded_ring` (background fill first, then ring outline) rather than full-fill + inset background so translucent backgrounds stay real.
- Use `interaction.activated` (not `pressed`) for drag anchors. Gate OS/window calls on actual changes. Skip work on zero-size or out-of-paint rects (`detail::outside_paint`).
- Overlapping hit rects use last-submitted capture; keep drag handles disjoint when press-edge effects must be exclusive.

## Verification
- Build & run headless core tests (`pui_core_tests` must print `all core tests passed` and exit 0) and `python tools/check_invariants.py`.
- Every feature or bug fix lands with a headless `PUI_TEST` regression in `tests/` (expected violations are captured, never printed). Never regenerate goldens/fixtures (`--update`) to hide a bug or backend difference.
