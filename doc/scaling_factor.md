# UI Scaling Factor — Technical Implementation Plan

## 1. Overview & Goals

This plan introduces a global **Interface Scaling Factor** setting that scales the entire MyCDs GUI uniformly relative to the current `100%` baseline:

- **Supported range:** `50%`, `60%`, `70%`, `80%`, `90%`, `100%` (default), `110%`, `120%` (discrete `10%` steps).
- **Full-interface scope:** Scales the player deck (7-segment VFD display, 24-LED VU meter, transport buttons, rotary knobs), playlist, CD cover panel, eject menu screens, settings controls, and SDL window size constraints proportionally.
- **Crisp vector & glyph rendering:** Preserves native physical-pixel sharpness for both custom `ImDrawList` vector geometry and dynamic fonts at every scale factor (avoiding blurry post-process FBO upscaling/downscaling).
- **Zero widget-code churn:** Leaves existing logical widget coordinates (`LayoutConstants::kDeckWidth = 680.0f`, `40x76` 7-segment digit templates, `17px` VU LEDs, bevels, and layout breakpoints) untouched, automatically benefiting `HiFiRackEngine` and any future `IUiEngine` implementation.
- **Orthogonal to Font Size & OS HiDPI:** Composes cleanly with the existing **Font Size** setting (`AppFontSize` via `ImGuiStyle::FontScaleMain`) and native display DPI scaling (`SDL_WINDOW_HIGH_PIXEL_DENSITY`).

---

## 2. Architectural Approach: Logical Viewport Scaling

### 2.1 Why Viewport-Boundary Scaling Beats Per-Widget Scaling

`src/gui/` draws hardware-styled panels and controls using hundreds of fixed logical-pixel coordinates across `cd_layout.h`, `cd_display_widget.cpp`, `cd_volume_meter_widget.cpp`, `cd_controls_widget.cpp`, `cd_ui_style.cpp`, `cd_eject_menu_widget.cpp`, and `src/gui/screens/*.cpp`. Threading a `scale` multiplier through every draw primitive and font call would touch ~15 files and risk subtle alignment bugs.

Instead, MyCDs runs on **SDL3 + OpenGL3 + Dear ImGui 1.93.1**, which natively separates **logical UI coordinates** (`io.DisplaySize`) from **physical framebuffer pixel density** (`io.DisplayFramebufferScale`). Applying scale factor $S = \text{ui\_scale\_percent} / 100.0 \in [0.5, 1.2]$ at the `GuiApplication` boundary gives us three clean coordinate spaces:

```mermaid
flowchart LR
    Logical["Logical UI Space (ImGui)\nDeck = 680x464, Min Window = 728x504\nUnchanged across all widgets"]
    Window["SDL Window Space (Desktop Points)\nwindow_size = round(logical_size * S)\nMouse events divided by S"]
    Physical["Physical GL Framebuffer (Pixels)\nfb_size = window_size * native_dpi\nDisplayFramebufferScale = native_dpi * S"]

    Logical -->|"x S"| Window
    Window -->|"x native_dpi"| Physical
```

### 2.2 What Dear ImGui 1.93.1 + OpenGL3 Handles Automatically

When `io.DisplaySize` is divided by $S$ and `io.DisplayFramebufferScale` is multiplied by $S$ before `ImGui::NewFrame()`:

1. **Vector rasterization at full physical resolution:** `ImGui_ImplOpenGL3_RenderDrawData()` sets up its orthographic projection over `(0 .. DisplaySize)` while rendering into the full physical `glViewport(0, 0, fb_width, fb_height)` (since `DisplaySize * FramebufferScale == physical_fb_size`), and scales clip/scissor rectangles by `FramebufferScale`.
2. **Adaptive curve/circle tessellation:** `ImGui::NewFrame()` sets `g.CurrentPixelDensity = main_viewport->FramebufferScale.x` and propagates it to `ImDrawList::_SetPixelDensity()`, automatically adjusting segment counts for circles, arcs, and rounded corners (knobs, bolts, LEDs, bevels).
3. **Sharp dynamic font baking:** ImGui 1.93.1 automatically binds `ImFont::CurrentRasterizerDensity` to `CurrentPixelDensity`, baking glyphs in the font atlas at physical pixel resolution (`font_size * FontScaleMain * native_dpi * S`) rather than stretching pre-baked bitmaps.
4. **Responsive layout breakpoints preserved:** `compute_layout_plan()` continues operating in logical units (`avail_width = sdl_w / S`, `avail_height = sdl_h / S`), so `Dynamic`, `Horizontal`, and `Vertical` layout transitions happen at the exact same visual proportions regardless of scale.

---

## 3. Detailed Component Design

### 3.1 Settings Model & JSON Persistence

**Files:** `src/gui/cd_display_model.h`, `src/gui/eject_menu_state.h`, `src/gui/eject_menu_state.cpp`

1. **Constants & normalization helpers** (in `cd_display_model.h` or `cd_layout.h`):
   - `kMinUiScalePercent = 50`
   - `kMaxUiScalePercent = 120`
   - `kDefaultUiScalePercent = 100`
   - `kUiScaleStepPercent = 10`
   - `constexpr int normalize_ui_scale_percent(int percent) noexcept`: clamps to `[50, 120]` and rounds to the nearest multiple of `10` (e.g. `84 -> 80`, `15 -> 50`, `145 -> 120`).
   - `constexpr float ui_scale_factor(int percent) noexcept`: returns `static_cast<float>(normalize_ui_scale_percent(percent)) * 0.01f`.
2. **`AppSettings` extension** (`src/gui/cd_display_model.h`):
   ```cpp
   int ui_scale_percent{100};
   ```
3. **JSON load/save** (`src/gui/eject_menu_state.cpp`):
   - In `save_app_settings()`: write `writer.set_int("ui_scale_percent", normalize_ui_scale_percent(settings.ui_scale_percent));`.
   - In `load_app_settings()`: read `root.get_number("ui_scale_percent")`; if present, round to `int` and pass through `normalize_ui_scale_percent()`, otherwise retain default `100` for full backward compatibility with existing `settings.json` files.

### 3.2 SDL Window Geometry & Live Resize Ordering

**Files:** `src/gui/cd_layout.h`, `src/gui/cd_layout.cpp`, `src/gui/app/gui_application.cpp`

1. **Pure geometry scaling helper** (`scale_window_layout_geometry(const WindowLayoutGeometry& geom, float scale)` in `cd_layout.h` / `cd_layout.cpp`):
   - `min_width = std::max(1, static_cast<int>(std::ceil(static_cast<float>(geom.min_width) * scale)))`
   - `min_height = std::max(1, static_cast<int>(std::ceil(static_cast<float>(geom.min_height) * scale)))`
   - `default_width = std::max(min_width, static_cast<int>(std::lround(static_cast<float>(geom.default_width) * scale)))`
   - `default_height = std::max(min_height, static_cast<int>(std::lround(static_cast<float>(geom.default_height) * scale)))`
   - **Locked vs. unconstrained max dimensions:**
     - `0` (unlimited in `Dynamic`) stays `0`.
     - `LayoutConstants::kUnconstrainedMaxSize` (`16384`) stays `16384`.
     - Locked axes (`geom.max_height == geom.min_height` in `Horizontal`, or `geom.max_width == geom.min_width` in `Vertical`) map directly to `scaled.min_height` / `scaled.min_width` so `min == max` never diverges by 1 pixel due to `ceil` vs `lround`.
2. **Startup window creation** (`GuiApplication::run()`):
   - Scale `startup_geom` by `ui_scale_factor(startup_settings.ui_scale_percent)` before `SDL_CreateWindow()` and `apply_window_layout_geometry()` so the window opens directly at its scaled size without a post-creation resize jump.
3. **Live scale updates in `sync_settings()`**:
   - Track `int current_ui_scale_percent = normalize_ui_scale_percent(startup_settings.ui_scale_percent);`.
   - When `s.ui_scale_percent != current_ui_scale_percent`:
     - Compute `old_scale` and `new_scale`, and query current `SDL_GetWindowSize(window, &cur_w, &cur_h)`.
     - Compute target window size `target_w = std::lround(cur_w * (new_scale / old_scale))`, `target_h = std::lround(cur_h * (new_scale / old_scale))`, clamped to the new `[min, max]` bounds (preserving user-resized playlist/cover proportions).
     - **WM-safe constraint ordering (X11 & Wayland):** Temporarily relax window limits (`SDL_SetWindowMinimumSize(window, 1, 1)` and `SDL_SetWindowMaximumSize(window, 0, 0)`), call `SDL_SetWindowSize(window, target_w, target_h)` (unless `SDL_WINDOW_MAXIMIZED` or `SDL_WINDOW_FULLSCREEN`), and then apply the new `min_width`/`min_height` and `max_width`/`max_height`. This prevents window managers from rejecting a shrink below the old minimum or a grow above the old locked maximum.
     - Query `SDL_GetWindowSizeInPixels(window, &pw, &ph)` and invoke `active_engine->on_window_resized(pw, ph)`.

| Scale | Minimum Window (`Deck Only`) | Default `Horizontal` Window | Default `Vertical` Window |
| :---: | :---: | :---: | :---: |
| **50%** | `364 x 252` | `752 x 252` | `364 x 490` |
| **80%** | `583 x 404` | `1203 x 404` | `583 x 784` |
| **100%** | `728 x 504` | `1504 x 504` | `728 x 980` |
| **110%** | `801 x 555` | `1654 x 555` | `801 x 1078` |
| **120%** | `874 x 605` | `1805 x 605` | `874 x 1176` |

*(Values assume default `ItemSpacing.y = 4.0f`.)*

### 3.3 Frame Coordinate & Mouse Input Mapping

**File:** `src/gui/app/gui_application.cpp`

1. **SDL event forwarding (`process_event`)**:
   - Copy `SDL_Event scaled_ev = ev;` before calling `ImGui_ImplSDL3_ProcessEvent(&scaled_ev)`.
   - When `current_scale != 1.0f`:
     - For `SDL_EVENT_MOUSE_MOTION`: divide `scaled_ev.motion.x`, `scaled_ev.motion.y`, `scaled_ev.motion.xrel`, and `scaled_ev.motion.yrel` by `current_scale`.
     - (`SDL_EVENT_MOUSE_BUTTON_DOWN`/`UP` in `imgui_impl_sdl3` only reads button index, and `SDL_EVENT_MOUSE_WHEEL` reports scroll ticks.)
2. **Per-frame `ImGui_ImplSDL3_NewFrame()` boundary**:
   - Before calling `ImGui_ImplSDL3_NewFrame()`:
     - If `io.WantSetMousePos && current_scale != 1.0f`, multiply `io.MousePos.x *= current_scale` and `io.MousePos.y *= current_scale` so `SDL_WarpMouseInWindow()` receives SDL window coordinates.
   - Immediately after calling `ImGui_ImplSDL3_NewFrame()` and **before** `ImGui::NewFrame()`:
     - **Unfocused X11 global-mouse fallback correction:** When `SDL_GetMouseFocus() == nullptr`, `ImGui_ImplSDL3_UpdateMouseData()` queues `io.AddMousePosEvent(win_rel_x, win_rel_y)` in unscaled SDL window coordinates. If `current_scale != 1.0f` and `SDL_GetMouseFocus() == nullptr` (while the app has keyboard focus and no mouse buttons down), queue a replacement `io.AddMousePosEvent(win_rel_x / current_scale, win_rel_y / current_scale)` (guarded against `-FLT_MAX`) so hover state never jumps when the window is focused without mouse hover.
     - Scale display metrics:
       ```cpp
       io.DisplaySize.x /= current_scale;
       io.DisplaySize.y /= current_scale;
       io.DisplayFramebufferScale.x *= current_scale;
       io.DisplayFramebufferScale.y *= current_scale;
       ```
3. **Borderless hit-testing, resize grip, and X11 drag handling**:
   - Scale the borderless resize corner hit zone proportionally with a sensible floor: `resize_corner_px = std::max(12, static_cast<int>(std::lround(kBorderlessResizeCornerSize * current_scale)))`.
   - `borderless_hit_test()` operates directly in SDL window coordinates (`SDL_Point* area` vs `SDL_GetWindowSize()`), using `resize_corner_px`.
   - In the X11 manual borderless interaction block, convert ImGui logical mouse coordinates back to SDL window coordinates (`local_x = static_cast<int>(std::lround((mouse_pos.x - viewport->WorkPos.x) * current_scale))`) before calling `is_in_bottom_right_resize_corner()`, keeping the visual resize grip (`draw_borderless_resize_grip` in logical coordinates) and the hit-test box aligned.
   - X11 window dragging uses `SDL_GetGlobalMouseState()` and `SDL_GetWindowPosition()` (both in desktop coordinates), so window dragging already tracks 1:1 with no drift.

### 3.4 Density-Aware Brushed-Metal FBO Cache

**Files:** `src/gui/cd_brushed_metal.h`, `src/gui/cd_brushed_metal.cpp`

Currently, `CdBrushedMetal::RenderBackground()` caches the window faceplate into an FBO sized to `(int)screen_size.x x (int)screen_size.y` (logical units) with `draw_data.FramebufferScale = (1.0f, 1.0f)`. Under scaling:
- At `110%`–`120%` (or on native HiDPI displays), baking at logical size and stretching to physical pixels softens the 1px brushed-metal hairlines and chamfer lines.
- At `50%`–`90%`, baking a logical `1504px`-wide FBO for a `752px` physical window wastes VRAM and downsamples high-frequency hairline grain through a single `GL_LINEAR` tap without mipmaps.

**Solution:**
1. Add a density-aware overload `bool RebuildCache(int logical_width, int logical_height, const ImVec2& fb_scale, const UiTheme& theme)` (keeping `RebuildCache(int width, int height, const UiTheme& theme)` as a wrapper passing `ImVec2(1.0f, 1.0f)` so existing tests remain unchanged).
2. Compute physical FBO dimensions:
   - `fb_w = std::max(1, static_cast<int>(std::lround(logical_width * fb_scale.x)))`
   - `fb_h = std::max(1, static_cast<int>(std::lround(logical_height * fb_scale.y)))`
3. Allocate `cached_texture_id_` at `(fb_w, fb_h)`, record `RenderBackgroundDirect()` in logical coordinates `(0, 0) .. (logical_width, logical_height)`, set `draw_data.DisplaySize = ImVec2(logical_width, logical_height)` and `draw_data.FramebufferScale = fb_scale`, and render with `glViewport(0, 0, fb_w, fb_h)`.
4. In `RenderBackground()`, read `ImGui::GetIO().DisplayFramebufferScale` (clamping `<= 0.0f` components to `1.0f` for headless contexts) and rebuild the cache whenever physical `(fb_w, fb_h)` or logical `(logical_w, logical_h)` changes.

This keeps the brushed-metal faceplate 1:1 pixel-accurate across `50%..120%` UI scaling **and** improves crispness on native HiDPI / Wayland fractional-DPI displays.

### 3.5 Settings Screen UI

**File:** `src/gui/screens/settings_screen.cpp`

- **Settings -> Interface tab (`RenderInterfaceSettingsTab`)**:
  - Add an **Interface Scale:** dropdown (`##UiScale`) right below **Font:** (or above **Layout:**) with options:
    - `50%`, `60%`, `70%`, `80%`, `90%`, `100% (Default)`, `110%`, `120%`
  - Helper caption: `"Scales the entire player interface and window dimensions proportionally."`
  - No global keyboard shortcuts are added; scaling is configured exclusively via the Settings screen.

---

## 4. Edge Cases & Visual Trade-Offs

1. **Thin 1px strokes at `50%`–`70%`:**
   Bevel highlights, screw rings, and unlit VU LED borders (`1.0f` logical thickness) map to `0.5px–0.7px` physical strokes. Dear ImGui's anti-aliased line fringe (`ImGuiStyle::AntiAliasedLines`) converts sub-pixel widths into smooth alpha attenuation rather than dropping lines, keeping panels clean (just slightly softer at `50%`).
2. **Small screens at `110%`–`120%`:**
   At `120%`, the minimum deck-only window is `874 x 605`, which fits comfortably on `1366 x 768` and `1280 x 720` displays. If the default horizontal width (`1805px` at `120%`) exceeds a narrow monitor's work area, the OS window manager clamps the window width; in `Dynamic` layout mode, `io.DisplaySize.x = clamped_w / 1.2f` automatically adapts/collapses the playlist without clipping the mandatory deck.
3. **Interaction with `AppFontSize`:**
   `AppFontSize` (`Small 85%` .. `Extra Large 150%`) continues to adjust `ImGuiStyle::FontScaleMain` inside logical space. Users who shrink the player chassis to `60%` or `70%` can still select `Medium (115%)` or `Large (130%)` font size if they want larger playlist/browser text inside a compact deck.

---

## 5. Phased Implementation & Verification Plan

### Phase 1 — Settings Model & Persistence
- Add `ui_scale_percent` and `normalize_ui_scale_percent()` / `ui_scale_factor()` helpers to `src/gui/cd_display_model.h`.
- Extend `load_app_settings()` and `save_app_settings()` in `src/gui/eject_menu_state.cpp`.
- **Tests:** Add round-trip, default-fallback (missing key -> `100%`), clamping (`10% -> 50%`, `200% -> 120%`), and step-snapping (`86% -> 90%`) unit tests.

### Phase 2 — Window Geometry Scaling
- Add `scale_window_layout_geometry()` in `src/gui/cd_layout.h` / `src/gui/cd_layout.cpp`.
- **Tests:** Add unit tests in `tests/ui_engine_tests.cpp` verifying scaled `min`/`max`/`default` dimensions across `Dynamic`, `Horizontal` (locked `min_height == max_height`), and `Vertical` (locked `min_width == max_width`) for `50%`, `100%`, and `120%`.

### Phase 3 — Viewport Transform, Input Mapping & Brushed-Metal Cache
- Wire startup and live `ui_scale_percent` handling, WM-safe min/max/size updates, mouse coordinate scaling, and borderless hit-test scaling in `src/gui/app/gui_application.cpp`.
- Add `fb_scale`-aware FBO sizing/rendering to `CdBrushedMetal` (`src/gui/cd_brushed_metal.h`, `src/gui/cd_brushed_metal.cpp`).
- **Tests:** Extend `tests/cd_brushed_metal_tests.cpp` and `tests/ui_engine_tests.cpp` (headless rendering across `50%..120%` scales with simulated `DisplaySize` / `DisplayFramebufferScale`).

### Phase 4 — Settings UI & Manual QA
- Add the **Interface Scale** combo box in `src/gui/screens/settings_screen.cpp`.
- **Verification:**
  - Run full CTest suite (`ctest --test-dir build --output-on-failure`).
  - Verify live scaling across `50%..120%` in `Dynamic`, `Horizontal`, and `Vertical` modes, both bordered and borderless (drag + bottom-right resize grip), on X11/Wayland.
