# UI Engines & Theming Support — Technical Refactoring Plan

## 1. Executive Summary & Goals

Recent work on `feature/gui_improvements` delivered major UX capabilities—light theme support, embedded fonts and scaling, responsive horizontal/vertical layouts, icon/cover grids, and hardware-styled tabs. Because these features evolved organically on top of an initial single-theme prototype, `src/gui/` now suffers from tangled conditional coloring, duplicated palette constants, function-local `static` UI state, and oversized widget translation units.

This document defines an incremental, test-backed refactoring plan that introduces a strict architectural boundary between **UI Engines** and **UI Themes**:

- **UI Engine (Code):** A C++ implementation (`IUiEngine`) responsible for **layout geometry, window sizing constraints, widget hierarchy, custom indicators/controls, procedural textures/FBO caches, and draw-list topology**. An engine decides *what* widgets exist, *where* they are placed, and *how* they are drawn and interacted with.
- **UI Theme (Config / Data):** A purely declarative data model (`UiTheme`) defining **colors, semantic palettes, interaction-state color tables, glow/bloom alphas, ImGui style colors, and surface material parameters** (such as brushed-metal luminance, contrast, and tint). A theme contains zero layout logic and requires zero `if (is_light)` branches inside widget code.

### Primary Objectives
1. **Eliminate theme-branching spaghetti:** Remove all inline `IsLightTheme()` / `light ? ... : ...` checks and ~330 hardcoded `IM_COL32(...)` literals from widget rendering code.
2. **Flatten nested conditionals:** Replace multi-level state ternaries (`enabled x active x pressed x hovered x theme`) and ad-hoc keyboard/navigation `if`-chains with data-driven `StatefulColor` resolvers, reusable interaction controllers, and early-return helpers.
3. **Decouple UI state from rendering:** Eliminate function-local `static` state and global singletons (`g_active_theme`, `GetBrushedMetal()`) so engines can be switched at runtime and tested deterministically.
4. **Break up monolithic GUI files:** Split `src/gui/cd_eject_menu_widget.cpp` (2,463 lines) and `src/gui/main.cpp` (892 lines) into focused, single-responsibility modules.
5. **Enable extensible Engines & user-configurable Themes:** Package the current brushed-metal interface as the default `HiFiRackEngine` with built-in (`dark`, `light`, and additional) themes, JSON theme file loading, and a clean plug-in seam for future UI engines (e.g., compact mini-player or modern flat deck).

---

## 2. Current Codebase Diagnosis

An audit of `src/gui/` (~10,700 lines of C++ excluding `embedded_fonts.h`) identified six concrete root causes of complexity:

### 2.1 Incomplete Palette Extraction & Scattered `IsLightTheme()` Branches
`UiThemePalette` in `src/gui/cd_ui_style.h` defines 35 color fields, but most widgets still compute colors inline:
- **Hardcoded `IM_COL32` literals:** `cd_eject_menu_widget.cpp` (84), `cd_ui_style.cpp` (64), `cd_display_widget.cpp` (40), `cd_volume_meter_widget.cpp` (38), `cd_brushed_metal.cpp` (31), `cd_controls_widget.cpp` (28), `cd_playlist_widget.cpp` (19), `cd_ui_style.h` (18), `cd_cover_widget.cpp` (6), `main.cpp` (2).
- **Direct `IsLightTheme()` / `light_theme_` branches appear in 8 files** (`main.cpp`, `cd_ui_style.cpp`, `cd_brushed_metal.cpp`, `cd_controls_widget.cpp`, `cd_display_widget.cpp`, `cd_playlist_widget.cpp`, `cd_cover_widget.cpp`, `cd_eject_menu_widget.cpp`). Even `cd_ui_style.cpp` bypasses `UiThemePalette` in `DrawHardwareButtonLabel()` and `RenderHardwareTextButton()`.
- **Visual inconsistencies caused by missed branches:**
  - `ScopedSearchBarStyle` (`cd_eject_menu_widget.cpp:468-480`) hardcodes a dark charcoal `FrameBg` (`0.08, 0.11, 0.14`) even when the Light theme is active.
  - `glClearColor(0.08f, 0.08f, 0.09f, 1.0f)` is hardcoded to dark charcoal in both `main.cpp:873` and `CdBrushedMetal::RebuildCache()` (`cd_brushed_metal.cpp:421`).
  - Unused legacy `constexpr ImU32` palette blocks remain at the top of `cd_display_widget.cpp`, `cd_playlist_widget.cpp`, `cd_volume_meter_widget.cpp`, and `cd_ui_style.h`.

### 2.2 Multi-Axis Nested Conditionals ("Ternary Pyramids")
Widget rendering functions routinely evaluate **4 to 5 orthogonal axes** simultaneously (`theme` x `enabled` x `selected/active` x `hovered/pressed` x `domain item type`), producing deeply nested ternaries and `if/else` blocks. Examples:
- `DrawBrowserEntryIcon()` (`cd_eject_menu_widget.cpp:721-807`): nested `light ? (is_parent ? ... : (is_selected ? ... : (hovered ? ... : ...)))` blocks for folders, parent links, disc images, and generic files.
- `DrawCdRomDriveIcon()` & `RenderCdLoadScreen()` (`cd_eject_menu_widget.cpp:137-226, 344-406`): nested branches mixing drive disc presence, selection, hover, and light/dark colors.
- `RenderHardwareKnob()` (`cd_controls_widget.cpp:334-452`): per-tick balance/volume lighting logic intertwined with light/dark inline literals for shadows, 36 knurl teeth, 3 concentric grooves, center cap, and value text.

### 2.3 Monolithic Files Mixing Layout, Input, State, and Drawing
- `src/gui/cd_eject_menu_widget.cpp` (**2,463 lines**) combines sidebar layout, keyboard shortcut routing, drive enumeration UI, a full dual-mode (`List`/`Icons`) file browser with custom keyboard capture, a dual-mode (`List`/`Covers`) library browser with responsive horizontal/vertical track-preview splitting, a responsive multi-tab disc info & inlay viewer, a tabbed settings editor, and custom vector icon drawing.
- `src/gui/main.cpp` (**892 lines**) mixes CLI parsing, SDL3/OpenGL lifecycle, Wayland/X11 borderless hit-testing and resize-grip drawing, dynamic VSync/idle sleep scheduling, font atlas construction, global keyboard shortcut polling, periodic state persistence, and root widget dispatch.

### 2.4 Hidden `static` Widget State & Global Singletons
- **Global singletons:** `g_active_theme` (`cd_ui_style.cpp`) and `g_brushed_metal_instance` (`cd_brushed_metal.cpp`) implicitly couple every widget to global mutable state.
- **Function-local `static` variables:**
  - `cd_eject_menu_widget.cpp`: `s_state` (`PersistentUiState`), `state` (`CdScreenState`), `browser` (`FileBrowserState`), `path_buf`, `synced_dir`, `parent_selected`, `library` (`LibraryCatalogState`), `search_buf`, `info_state` (`DiskInfoState`), `narrow_tab`, `status_msg`, `active_tab`, `prev_screen`.
  - `cd_controls_widget.cpp`: `s_prev_tracker`, `s_next_tracker`.
  - `cd_playlist_widget.cpp`: `dblclick_suppress_track`.
  - `main.cpp`: `vol_hold_seconds`, `last_persist_ticks`.
  These hidden statics prevent clean state resets, complicate unit tests running multiple scenarios in one binary, and block runtime switching between UI engines.

### 2.5 Layout Coupling Between `main.cpp` and Fixed Deck Constants
`src/gui/cd_layout.h` hardcodes `HiFiRackEngine`-specific dimensions (`kDeckWidth = 680.0f`, `kDisplayHeight = 250.0f`, `kMeterHeight = 90.0f`, `kControlsHeight = 116.0f`) and `main.cpp` calls `compute_window_layout_geometry()` directly to configure `SDL_SetWindowMinimumSize` / `SDL_SetWindowMaximumSize`. A second UI engine with different deck proportions cannot define its own window constraints until window geometry queries move behind `IUiEngine`.

### 2.6 Repetitive Hand-Rolled Config Serialization
`src/gui/eject_menu_state.cpp` (`load_app_settings` / `save_app_settings`) uses ad-hoc line-by-line `std::string::find` lambdas for each setting. Supporting data-driven theme files and engine/theme IDs calls for a clean, reusable key-value / JSON reader-writer utility with strict validation and default fallbacks.

---

## 3. Target Architecture: UI Engines vs. Themes

```mermaid
flowchart TD
    subgraph AppShell["Application Shell (src/gui/app/)"]
        Main["GuiApplication (SDL3 + OpenGL + Frame Pacer)"]
        Input["Shortcut & Input Router"]
        Fonts["FontManager"]
    end

    subgraph StateLayer["Presentation State (Engine-Agnostic)"]
        Session["GuiSessionState"]
        Model["CdDisplayModel"]
        MenuState["FileBrowser / Library / DiskInfo / Settings State"]
    end

    subgraph ThemeLayer["UI Theme System (Data / Config)"]
        ThemeReg["ThemeRegistry & JSON Loader"]
        Theme["UiTheme (Semantic Tokens + Material Params)"]
    end

    subgraph EngineLayer["UI Engine System (Code)"]
        EngineIf["IUiEngine Interface"]
        HiFi["HiFiRackEngine (Brushed Metal + VFD + LED VU + Knobs)"]
        FutureEng["Future Engines (e.g. CompactBarEngine / RetroLcdEngine)"]
    end

    Main --> Input
    Main --> Fonts
    Main --> Session
    Session --> Model
    Session --> MenuState
    Main --> ThemeReg
    ThemeReg --> Theme
    Main --> EngineIf
    EngineIf <|.. HiFi
    EngineIf <|.. FutureEng
    HiFi -->|"Reads tokens (no theme ifs)"| Theme
    HiFi -->|"Renders & mutates"| Session
    FutureEng -->|"Reads tokens"| Theme
    FutureEng -->|"Renders & mutates"| Session
```

### 3.1 Separation of Responsibilities

| Concern | Owner | Representation | Examples |
| :--- | :--- | :--- | :--- |
| Window min/max/default dimensions & resize axis rules | **UI Engine** | C++ methods on `IUiEngine` | `680px` fixed deck + collapsible right/bottom playlist vs. `480x140` mini-bar |
| Widget placement, responsive breakpoints, split ratios | **UI Engine** | C++ layout planner per engine | `HiFiLayoutPlanner`, compact sidebar threshold, cover visibility |
| Control & indicator geometry / metaphors | **UI Engine** | C++ widget & primitive renderers | 7-segment slanted digits, 24-LED VU meter, rotary knurled knobs, corner hex bolts |
| GPU caches & procedural surface synthesis algorithms | **UI Engine** | Engine-owned renderer state | `CdBrushedMetal` FBO cache + LCG streak algorithm (parameterized by theme data) |
| Colors, alphas, hover/active/disabled state tables | **UI Theme** | `UiTheme` POD structs / JSON | Charcoal + amber/cyan (`dark`), stainless + cobalt/sky (`light`), champagne + green VFD |
| Surface material parameters | **UI Theme** | `SurfaceMaterialParams` in `UiTheme` | `base_luminance = 40.0` vs `194.0`, `rgb_tint`, `grain_contrast`, chamfer alphas |
| Playback, CDDB, file browser, library search/sort | **Presentation State** | Pure C++ state classes | `CdDisplayModel`, `FileBrowserState`, `LibraryCatalogState`, `DiskInfoState` |

---

## 4. Theme System Design (Declarative Configuration)

### 4.1 Interaction State & `StatefulColor` (Eliminating Nested Ternaries)

Instead of writing nested ternary expressions at every call site, widget interaction state is captured in a small value struct and resolved through a uniform lookup:

```cpp
namespace mycds::gui {

struct WidgetState {
    bool enabled{true};
    bool hovered{false};
    bool pressed{false};
    bool active{false}; // toggled on, selected, or currently playing
};

struct StatefulColor {
    ImU32 normal{};
    ImU32 hovered{};
    ImU32 pressed{};
    ImU32 active{};
    ImU32 disabled{};

    [[nodiscard]] constexpr ImU32 resolve(const WidgetState& s) const noexcept {
        if (!s.enabled) return disabled;
        if (s.pressed)  return pressed;
        if (s.active)   return active;
        if (s.hovered)  return hovered;
        return normal;
    }
};

struct GlowColor {
    ImU32 lit_core{};
    ImU32 lit_glow{};
    ImU32 lit_highlight{};
    ImU32 unlit{};
};

struct BevelColors {
    ImU32 top{};
    ImU32 left{};
    ImU32 bottom{};
    ImU32 right{};
};

} // namespace mycds::gui
```

**Before (current `cd_ui_style.cpp` / `cd_eject_menu_widget.cpp`):**
```cpp
const ImU32 col = !enabled
    ? pal.accent_disabled
    : ((is_active || pressed)
        ? pal.accent_glow_core
        : (hovered ? pal.accent_bright : (IsLightTheme() ? pal.accent_muted : IM_COL32(110, 210, 235, 235))));
```

**After:**
```cpp
const ImU32 col = theme.controls.button_label.resolve(state);
```

### 4.2 Semantic `UiTheme` Hierarchy

`UiTheme` groups all visual tokens into cohesive semantic sub-palettes so every widget reads named tokens with zero magic `IM_COL32` literals:

```cpp
struct SurfaceMaterialParams {
    float base_luminance{40.0f};
    float min_luminance{10.0f};
    float max_luminance{95.0f};
    float grain_contrast{1.0f};
    float tint_r{0.96f};
    float tint_g{0.98f};
    float tint_b{1.04f};
    ImU32 fallback_fill{};
    ImU32 ambient_top{};
    ImU32 ambient_bottom{};
};

struct ChassisTokens {
    SurfaceMaterialParams metal{};
    ImVec4 window_clear_color{};
    BevelColors outer_chamfer{};
    ImU32 outer_chamfer_secondary{};
    ImU32 outer_bottom_contact{};
    ImU32 panel_recess_tint{};
    ImU32 panel_bezel{};
    ImU32 panel_top_highlight{};
    ImU32 silkscreen_label{};
    ImU32 divider_shadow{};
    ImU32 divider_highlight{};
    ImU32 resize_grip_dark{};
    ImU32 resize_grip_light{};

    // Corner bolts & panel screws
    ImU32 bolt_well_fill{};
    ImU32 bolt_well_ring{};
    ImU32 bolt_head_fill{};
    ImU32 bolt_head_outer_ring{};
    ImU32 bolt_head_inner_ring{};
    ImU32 bolt_specular_arc{};
    ImU32 bolt_shadow_arc{};
    ImU32 bolt_hex_fill{};
    ImU32 bolt_hex_outline{};
    ImU32 bolt_hex_highlight{};
    ImU32 screw_fill{};
    ImU32 screw_ring{};
    ImU32 screw_slot{};
};

struct ControlTokens {
    ImU32 socket_bg{};
    ImU32 socket_inner_shadow{};
    ImU32 socket_bezel_light{};

    StatefulColor button_face{};
    BevelColors bevel_raised{};
    BevelColors bevel_depressed{};

    StatefulColor icon_accent{};
    StatefulColor button_label{};
    ImU32 label_etched_shadow{};
    ImU32 icon_drop_shadow{};

    // 3-tier diffused backlight bloom (bright = active/pressed, dim = idle/hovered)
    ImU32 bloom_outer_bright{};
    ImU32 bloom_outer_dim{};
    ImU32 bloom_mid_bright{};
    ImU32 bloom_mid_dim{};
    ImU32 bloom_inner_bright{};
    ImU32 bloom_inner_dim{};

    // Hardware toggle mini-LED & record button lens
    ImU32 mini_led_well{};
    ImU32 mini_led_off{};
    StatefulColor record_lens{};
    GlowColor record_bloom{};
    ImU32 record_bezel_ring{};

    // Rotary hardware knobs
    ImU32 knob_drop_shadow{};
    StatefulColor knob_face{};
    ImU32 knob_knurl_light{};
    ImU32 knob_knurl_dark{};
    ImU32 knob_groove_outer{};
    ImU32 knob_groove_mid{};
    ImU32 knob_groove_inner{};
    ImU32 knob_cap_fill{};
    ImU32 knob_cap_border{};
    ImU32 knob_cap_highlight{};
    ImU32 knob_tick_unlit{};
    ImU32 knob_title_text{};
    StatefulColor knob_value_text{};
};

struct DisplayTokens {
    ImU32 glass_bg{};
    ImU32 glass_bezel{};
    ImU32 glass_bottom_highlight{};
    ImU32 glass_glare_top_left{};
    ImU32 glass_glare_top_right{};

    GlowColor primary_segment{};   // Amber in Dark, Sky-Blue in Light
    GlowColor record_segment{};    // Red recording counter
    ImU32 header_text{};
    ImU32 muted_text{};
    ImU32 divider_line_top{};
    ImU32 divider_line_bottom{};

    // Status indicator tiles (REPEAT, SHUFFLE, CLOUD, CDDB)
    ImU32 tile_bg{};
    ImU32 tile_border_unlit{};
    ImU32 tile_border_ok{};
    ImU32 tile_border_error{};
    ImU32 tile_hover_ok{};
    ImU32 tile_hover_error{};
    GlowColor status_ok{};
    GlowColor status_error{};

    // Segmented progress bar
    ImU32 progress_glow_outer{};
    ImU32 progress_glow_inner{};
    ImU32 progress_hover_fill{};
    ImU32 progress_hover_outline{};

    // VU meter LEDs, scale, badges, and peak indicator
    GlowColor vu_green{};
    GlowColor vu_yellow{};
    GlowColor vu_red{};
    ImU32 vu_led_well{};
    ImU32 vu_led_unlit_border{};
    ImU32 vu_scale_tick_normal{};
    ImU32 vu_scale_text_normal{};
    ImU32 vu_scale_tick_warn{};
    ImU32 vu_scale_text_warn{};
    ImU32 vu_scale_tick_clip{};
    ImU32 vu_scale_text_clip{};
    ImU32 vu_badge_bg{};
    ImU32 vu_badge_border{};
    ImU32 vu_peak_active_border{};
    ImU32 vu_peak_active_text{};
    ImU32 vu_peak_unlit_bg{};
    ImU32 vu_peak_unlit_border{};
    ImU32 vu_peak_unlit_text{};

    // Playlist rows & scrollbar
    ImU32 playlist_active_bg{};
    ImU32 playlist_active_border{};
    ImU32 playlist_hover_bg{};
    ImVec4 scrollbar_bg{};
    ImVec4 scrollbar_grab{};
    ImVec4 scrollbar_grab_hovered{};
    ImVec4 scrollbar_grab_active{};
};

struct ContentTokens {
    ImVec4 panel_child_bg{};
    ImVec4 text_primary{};
    ImVec4 text_secondary{};
    ImVec4 text_disabled{};
    ImVec4 text_section_header{};
    ImVec4 text_accent{};
    ImVec4 text_success{};
    ImVec4 text_warning{};
    ImVec4 text_error{};
    ImU32 search_match_highlight{};

    // Search / path input framing
    ImVec4 input_bg{};
    ImVec4 input_bg_hovered{};
    ImVec4 input_bg_active{};
    ImVec4 input_border{};

    // Selectable cards (CD drives, file browser icons, library covers)
    StatefulColor card_bg{};
    StatefulColor card_border{};
    ImU32 card_title{};
    ImU32 card_subtitle{};
    ImU32 card_meta{};

    // Vector artwork (optical disc, jewel case, folder, parent folder, generic file)
    ImU32 cover_bg{};
    ImU32 cover_border{};
    ImU32 jewel_spine_bg{};
    ImU32 jewel_spine_line{};
    StatefulColor disc_fill{};
    StatefulColor disc_rim{};
    ImU32 disc_ring_mid{};
    ImU32 disc_ring_inner{};
    ImU32 disc_sheen{};
    ImU32 disc_empty_fill{};
    ImU32 disc_empty_rim{};
    ImU32 drive_slot_bg{};
    ImU32 drive_eject_fill{};
    ImU32 drive_eject_border{};
    ImU32 folder_fill{};
    StatefulColor folder_rim{};
    ImU32 parent_folder_fill{};
    StatefulColor parent_folder_rim{};
    ImU32 file_doc_fill{};
    StatefulColor file_doc_rim{};
    ImU32 file_doc_lines{};
};

struct ImGuiBaseColors {
    bool use_light_preset{false};
    ImVec4 text{};
    ImVec4 text_disabled{};
    ImVec4 popup_bg{};
    ImVec4 border{};
    ImVec4 frame_bg{};
    ImVec4 frame_bg_hovered{};
    ImVec4 frame_bg_active{};
    ImVec4 check_mark{};
    ImVec4 button{};
    ImVec4 button_hovered{};
    ImVec4 button_active{};
    ImVec4 header{};
    ImVec4 header_hovered{};
    ImVec4 header_active{};
};

struct UiTheme {
    std::string id;           // e.g. "dark", "light", "champagne_vfd"
    std::string display_name; // e.g. "Dark (Brushed Charcoal)"
    std::uint64_t revision{1}; // Incremented on reload so engines invalidate FBO/texture caches

    ChassisTokens chassis{};
    ControlTokens controls{};
    DisplayTokens display{};
    ContentTokens content{};
    ImGuiBaseColors imgui{};
};
```

### 4.3 Built-In Presets & External Theme Config Files

1. **Built-in `constexpr` / compiled presets (`ThemeRegistry`):**
   - `dark` — *Dark (Brushed Charcoal)*: Cool charcoal metal, cyan backlit buttons, amber VFD digits, classic green/yellow/red LEDs.
   - `light` — *Light (Stainless Steel)*: Brushed stainless steel, cobalt backlit buttons, sky-blue VFD digits, crisp daylight cards.
   - Additional low-cost showcase themes enabled once tokens are extracted (e.g., `champagne_amber` — vintage silver/champagne aluminum with warm amber display; `phosphor_green` — dark anodized chassis with classic green VFD and emerald accents).
2. **External JSON Theme Files (`~/.config/mycds/themes/*.json`):**
   - Every external theme specifies `"base": "dark"` or `"base": "light"` so authors only override the tokens they want to customize; missing keys inherit safely from the base preset.
   - Colors use readable `#RRGGBB` or `#RRGGBBAA` hex strings.
   - Example user theme config:
     ```json
     {
       "id": "warm_champagne",
       "name": "Vintage Champagne & Amber",
       "base": "light",
       "chassis": {
         "metal": {
           "base_luminance": 202.0,
           "min_luminance": 162.0,
           "max_luminance": 238.0,
           "tint_r": 1.03,
           "tint_g": 1.00,
           "tint_b": 0.93
         }
       },
       "display": {
         "glass_bg": "#100C08FF",
         "primary_segment": {
           "lit_core": "#FFB418FF",
           "lit_glow": "#FF82004B",
           "unlit": "#2E1606D2"
         }
       }
     }
     ```
   - `ThemeRegistry` discovers built-in themes + valid files in `$XDG_CONFIG_HOME/mycds/themes/` (or `~/.config/mycds/themes/`), logs non-fatal warnings on malformed JSON without crashing, and falls back to `"dark"` if a configured theme ID is missing.

---

## 5. UI Engine System Design (Code Architecture)

### 5.1 `IUiEngine` Contract

A UI Engine encapsulates widget layout, window geometry rules, GPU resources, and rendering code:

```cpp
namespace mycds::gui {

struct UiEngineDescriptor {
    std::string_view id;           // e.g. "hifi_rack"
    std::string_view display_name; // e.g. "Hi-Fi Component Rack"
    std::string_view description;
};

struct UiFrameContext {
    const UiTheme& theme;
    ImVec2 viewport_pos{};
    ImVec2 viewport_size{};
    bool borderless_window{false};
    bool window_maximized{false};
    double delta_time_seconds{0.0};
};

class IUiEngine {
public:
    virtual ~IUiEngine() = default;

    [[nodiscard]] virtual UiEngineDescriptor descriptor() const noexcept = 0;

    /// Lifecycle hooks for OpenGL textures / FBO caches owned by the engine.
    virtual bool initialize_gl_resources() = 0;
    virtual void shutdown_gl_resources() noexcept = 0;
    virtual void on_window_resized(int pixel_width, int pixel_height) = 0;
    virtual void on_theme_changed(const UiTheme& theme) = 0;

    /// Engine-defined window sizing and borderless resize constraints.
    [[nodiscard]] virtual WindowLayoutGeometry compute_window_geometry(
        LayoutMode layout_mode,
        float item_spacing_y) const = 0;

    /// Optional idle-loop wakeup hint (e.g. time until next colon or CDDB indicator blink).
    [[nodiscard]] virtual int compute_idle_wait_timeout_ms(
        const GuiSessionState& state) const noexcept = 0;

    /// Renders the entire client area (background, active player view or eject menu, borderless grip).
    virtual void render(GuiSessionState& state, const UiFrameContext& frame) = 0;
};

} // namespace mycds::gui
```

### 5.2 `GuiSessionState` (Eliminating Static Widget State)

All presentation state currently trapped in function-local `static` variables moves into a single, explicit `GuiSessionState` object owned by the application (and constructible headlessly in unit tests):

```cpp
struct SeekHoldTracker {
    double press_start_time{0.0};
    bool is_held{false};
    bool did_long_press{false};

    /// Updates hold state; triggers on_short_click() on release or on_hold_seek(dt) after threshold.
    template <typename ShortClickFn, typename HoldSeekFn>
    void update(bool button_active, double now, double dt,
                ShortClickFn&& on_short_click, HoldSeekFn&& on_hold_seek);
};

struct CdDriveScreenState {
    bool initialized{false};
    std::vector<mycds::CdDriveInfo> drives{};
    int selected_index{0};
    std::string status_message{};
    bool status_is_error{false};
};

struct ImageBrowserViewState {
    FileBrowserState browser{};
    std::string path_input{};
    std::filesystem::path synced_dir{};
    bool parent_selected{false};
};

struct LibraryScreenViewState {
    LibraryCatalogState catalog{};
    std::string search_input{};
};

struct DiskInfoViewState {
    DiskInfoState info{};
    int narrow_tab{0};
};

struct SettingsViewState {
    int active_tab{0};
    std::string status_message{};
};

struct GuiSessionState {
    CdDisplayModel model;
    PersistentUiState persistent;

    // Player view transient interaction state
    SeekHoldTracker prev_seek{};
    SeekHoldTracker next_seek{};
    int playlist_dblclick_suppress_track{-1};
    double volume_key_hold_seconds{0.0};

    // Eject menu per-screen state
    EjectMenuScreen previous_eject_screen{EjectMenuScreen::Cd};
    CdDriveScreenState cd_screen{};
    ImageBrowserViewState image_screen{};
    LibraryScreenViewState library_screen{};
    DiskInfoViewState disk_info_screen{};
    SettingsViewState settings_screen{};
};
```

Benefits:
- Switching UI engines at runtime (`Settings -> Interface -> UI Engine`) preserves the loaded disc, playback position, current directory, library search query, and active tab instantaneously because all engines operate on the same `GuiSessionState`.
- Every unit test gets a fresh `GuiSessionState` on the stack with zero cross-test pollution.

### 5.3 Concrete Engine #1: `HiFiRackEngine`

`HiFiRackEngine` encapsulates the existing vintage component-deck aesthetic, refactored into clean, theme-driven modules:
- **Owned Resources:** Owns a `CdBrushedMetal` member instance (removing the `GetBrushedMetal()` global singleton). `CdBrushedMetal::GeneratePixels()` accepts `const SurfaceMaterialParams&` instead of `bool light_theme`, and `RebuildCache()` clears its FBO with `theme.chassis.window_clear_color`.
- **Owned Layout:** Owns `HiFiLayoutPlanner` (`cd_layout.h/.cpp`), computing horizontal/vertical/dynamic rectangles for the VFD display, 24-LED VU meter, brushed-metal transport & rotary knob deck, optional square cover panel, and optional smoked-glass playlist.
- **Owned Primitives (`hifi_primitives`):** Hardware sockets, brushed button faces, corner bolts/screws, diffused glow primitives, rotary knobs, 7-segment display digits, square LEDs, and hardware nav/tab buttons—all accepting `const UiTheme&` explicitly.

### 5.4 Validating the Abstraction: Second Reference Engine (`CompactDeckEngine` — Phase 5 / Stretch)

To prove that `IUiEngine` is genuinely engine-agnostic rather than a thin wrapper around `HiFiRackEngine`, the architecture supports adding a second lightweight engine (e.g., `CompactDeckEngine`):
- Single compact horizontal transport bar (`~520x150` collapsed, expandable drawer for playlist/menu) using clean flat/beveled surfaces from `UiTheme`, linear progress scrubber, compact stereo bar meters, and volume slider instead of 270-degree rotary knobs and chassis bolts.
- Consumes the exact same `GuiSessionState` and `UiTheme` tokens without duplicating playback, CDDB, file browser, or library logic.

---

## 6. Proposed Directory & File Layout

```text
src/gui/
├── main.cpp                              # Thin entry point: CLI args + GuiApplication::run()
├── app/
│   ├── gui_application.h/.cpp            # SDL3/OpenGL init, frame pacing, window geometry sync
│   ├── font_manager.h/.cpp               # Embedded fonts loading & AppFont / AppFontSize application
│   └── input_shortcuts.h/.cpp            # Declarative shortcut tables (player & eject menu)
├── state/
│   ├── cd_display_model.h/.cpp           # Playback/CDDB/settings ViewModel (existing, settings updated)
│   ├── eject_menu_state.h/.cpp           # Pure C++ browser, library, disk info, persistence state
│   ├── gui_session_state.h/.cpp          # Aggregates CdDisplayModel + per-screen transient UI state
│   └── json_kv.h/.cpp                    # Minimal, dependency-free JSON reader/writer for settings & themes
├── theme/
│   ├── ui_theme.h                        # StatefulColor, GlowColor, Chassis/Control/Display/Content tokens
│   ├── theme_registry.h/.cpp             # Built-in presets (dark, light, ...), lookup, ImGui style apply
│   └── theme_loader.h/.cpp               # Loads & validates user theme JSON files against base presets
├── engine/
│   ├── ui_engine.h                       # IUiEngine interface, UiFrameContext, UiEngineDescriptor
│   ├── engine_registry.h/.cpp            # Factory & registry for available UI engines
│   └── hifi/
│       ├── hifi_rack_engine.h/.cpp       # IUiEngine implementation for the Hi-Fi brushed-metal rack
│       ├── hifi_layout.h/.cpp            # Deck constants, WindowLayoutGeometry, LayoutPlan
│       ├── hifi_brushed_metal.h/.cpp     # Procedural metal texture & FBO faceplate cache
│       ├── hifi_primitives.h/.cpp        # Sockets, brushed buttons, knobs, screws, diffused glow, cards
│       ├── widgets/
│       │   ├── display_widget.h/.cpp     # 7-segment VFD, status tiles, segmented seek bar
│       │   ├── volume_meter_widget.h/.cpp# Dual-channel 24-LED VU meter
│       │   ├── controls_widget.h/.cpp    # Transport buttons & rotary Volume/Balance knobs
│       │   ├── playlist_widget.h/.cpp    # Smoked-glass tracklist
│       │   ├── cover_widget.h/.cpp       # Main-screen CD cover summary block
│       │   └── artwork_draw.h/.cpp       # Shared vector disc, drive, jewel-case, folder, & file icons
│       └── screens/
│           ├── eject_menu_shell.h/.cpp   # Two-pane sidebar + content frame
│           ├── cd_load_screen.h/.cpp     # Optical drive cards & Load/Eject actions
│           ├── image_file_screen.h/.cpp  # List/Icon file browser & filter bar
│           ├── library_screen.h/.cpp     # List/Cover library catalog & track preview
│           ├── disk_info_screen.h/.cpp   # Multi-inlay cover viewer & editorial/tracks tabs
│           ├── settings_screen.h/.cpp    # Playback & Interface (Engine, Theme, Font, Layout) tabs
│           └── about_screen.h/.cpp       # About screen & shortcut reference
└── embedded_fonts.h                      # Existing compressed TTF font data
```

---

## 7. Key Code-Quality Refactoring Patterns

Beyond the Engine/Theme split, the refactoring enforces four rules to keep cyclomatic complexity low:

1. **Zero `IsLightTheme()` or raw `IM_COL32` in widgets/screens:**
   - Every widget and screen receives `const UiTheme& theme` (via `HiFiRenderContext`).
   - A CI/test grep check (`grep -rn "IsLightTheme" src/gui/` and checking `IM_COL32` outside `src/gui/theme/`) verifies that no ad-hoc colors leak back into widget code.
2. **Deduplicate vector artwork (`artwork_draw.h/.cpp`):**
   - Currently, stylized optical disc and jewel-case drawing logic is duplicated across `cd_cover_widget.cpp`, `DrawCdRomDriveIcon()`, `DrawBrowserEntryIcon()`, `RenderLibraryScreen()` cover cards, and `RenderDiskInfoScreen()` cover viewer—each with slightly different light/dark ternaries. Consolidating into `DrawStylizedOpticalDisc(...)` and `DrawJewelCasePlaceholder(...)` parameterized by `ContentTokens` deletes ~180 lines of repetitive drawing and conditional code.
3. **Table-driven keyboard & grid navigation:**
   - Replace the 100-line sequential key-polling blocks in `main.cpp` and `cd_eject_menu_widget.cpp` with declarative keybinding tables and a shared `GridNavigationHelper` (used by both the Image/File icon grid, CD drive grid, and Library cover grid).
4. **Settings backward compatibility:**
   - `AppSettings` replaces `AppTheme theme` enum with `std::string ui_engine{"hifi_rack"}` and `std::string theme_id{"dark"}`.
   - `load_app_settings()` preserves 100% backward compatibility with existing `~/.config/mycds/settings.json` files (`"theme": "dark"` and `"theme": "light"` map directly to `theme_id = "dark"` / `"light"`, and missing `"ui_engine"` defaults to `"hifi_rack"`).

---

## 8. Phased Implementation Plan

Each phase leaves the tree green (`cmake --build build && ctest --test-dir build --output-on-failure`) with zero compiler warnings under `-Wall -Wextra -Wpedantic` and preserves existing visual appearance and keyboard/mouse behavior.

### Phase 1 — Semantic `UiTheme` Model, `StatefulColor`, and Built-In Presets
- **Scope:**
  - Create `src/gui/theme/ui_theme.h` and `src/gui/theme/theme_registry.h/.cpp`.
  - Port `kDarkPalette` and `kLightPalette` plus all ~330 scattered widget colors into `MakeDarkTheme()` and `MakeLightTheme()`.
  - Fix the existing Light-theme visual bugs (`ScopedSearchBarStyle`, `glClearColor` in FBO and main loop) by routing them through `UiTheme`.
  - Parameterize `CdBrushedMetal::GeneratePixels()` with `SurfaceMaterialParams` instead of `bool light_theme`.
- **Deliverable:** `ThemeRegistry` compiles and unit tests verify token completeness, contrast invariants (e.g., text vs. background luminance separation), and `StatefulColor::resolve()` state precedence.

### Phase 2 — Migrate All Widgets & Primitives to `const UiTheme&` (Zero Theme `if`s)
- **Scope:**
  - Refactor `cd_ui_style`, `cd_brushed_metal`, `cd_display_widget`, `cd_volume_meter_widget`, `cd_controls_widget`, `cd_playlist_widget`, `cd_cover_widget`, and `cd_eject_menu_widget` to take `const UiTheme&` instead of calling `IsLightTheme()` or `GetThemePalette()`.
  - Extract shared disc/jewel-case/folder vector icons into `artwork_draw.h/.cpp`.
  - Delete `IsLightTheme()`, `g_active_theme`, and all dead `constexpr ImU32` blocks at the tops of widget `.cpp` files.
- **Deliverable:** Zero `IsLightTheme()` calls anywhere in `src/gui/`; zero `IM_COL32(...)` literals outside `src/gui/theme/` (except neutral geometry masks if any, such as `IM_COL32_WHITE` UV tint).

### Phase 3 — Extract `GuiSessionState` & Split `cd_eject_menu_widget.cpp` and `main.cpp`
- **Scope:**
  - Introduce `GuiSessionState` (`src/gui/state/gui_session_state.h/.cpp`) and `SeekHoldTracker`, removing all function-local `static` variables from widgets and screens.
  - Split `cd_eject_menu_widget.cpp` (2,463 lines) into `eject_menu_shell.cpp` and 6 focused screen files (`cd_load_screen.cpp`, `image_file_screen.cpp`, `library_screen.cpp`, `disk_info_screen.cpp`, `settings_screen.cpp`, `about_screen.cpp`).
  - Extract `FontManager`, `input_shortcuts`, and `GuiApplication` from `src/gui/main.cpp`, reducing `main.cpp` to <120 lines (CLI argument parsing + `GuiApplication` launch).
- **Deliverable:** Clean module boundaries; every screen file is ~150–400 lines with flat control flow and explicit state parameters.

### Phase 4 — Introduce `IUiEngine`, `EngineRegistry`, and `HiFiRackEngine`
- **Scope:**
  - Define `IUiEngine` (`src/gui/engine/ui_engine.h`) and `EngineRegistry`.
  - Wrap `CdBrushedMetal`, `HiFiLayoutPlanner`, player widgets, and eject menu screens inside `HiFiRackEngine` (removing the `GetBrushedMetal()` global singleton).
  - Move window min/max/default sizing and idle-blink timeout queries in `GuiApplication` to delegate to `active_engine_->compute_window_geometry(...)` and `active_engine_->compute_idle_wait_timeout_ms(...)`.
  - Update `AppSettings` (`ui_engine`, `theme_id`) and add an **Engine** selector alongside the **Theme** selector in `Settings -> Interface`.
- **Deliverable:** `GuiApplication` has zero direct dependency on `HiFiRackEngine` widgets, `cd_layout.h`, or `CdBrushedMetal`.

### Phase 5 — External JSON Theme Loader & Additional Theme / Engine Validation
- **Scope:**
  - Implement `src/gui/state/json_kv.h/.cpp` and `src/gui/theme/theme_loader.h/.cpp` supporting `#RRGGBB[AA]` hex colors and `"base": "dark" | "light"` inheritance from `~/.config/mycds/themes/*.json`.
  - Refactor `load_app_settings()` / `load_ui_state()` to use `json_kv` instead of ad-hoc `string::find` lambdas.
  - Add 1–2 built-in showcase themes (e.g., `champagne_amber`, `phosphor_green`) to validate that every widget adapts cleanly without code changes.
  - *(Optional / Stretch)* Implement a minimal `CompactDeckEngine` (or headless `MockUiEngine` in tests) to exercise runtime engine hot-swapping end-to-end.
- **Deliverable:** Users can drop custom `.json` theme files into `~/.config/mycds/themes/` and select them live in `Settings -> Interface`.

---

## 9. Testing & Verification Strategy

1. **Theme & Token Unit Tests (`tests/ui_theme_tests.cpp`):**
   - Verify `StatefulColor::resolve()` across all 16 combinations of `{enabled, hovered, pressed, active}`.
   - Validate all built-in themes in `ThemeRegistry` have non-zero alpha on essential foreground/surface tokens and satisfy basic contrast checks (`text_primary` vs `panel_child_bg`, `button_label` vs `button_face`, `primary_segment.lit_core` vs `glass_bg`).
   - Test JSON theme loading: partial overrides inheriting from `"dark"` / `"light"`, `#RRGGBB` and `#RRGGBBAA` parsing, invalid hex fallback, malformed JSON resilience, and legacy `"theme": "light"` `settings.json` migration.
2. **Engine Lifecycle & Headless Rendering Tests (`tests/ui_engine_tests.cpp`):**
   - Instantiate `HiFiRackEngine` with a fresh `GuiSessionState`, iterate through **every registered `UiTheme`** x **every layout mode (`Dynamic`, `Horizontal`, `Vertical`)** x **main player + all 6 Eject Menu screens (both List and Icon/Cover modes)** in a headless ImGui context, asserting non-empty vertex/command buffers and zero crashes.
   - Verify runtime theme switching increments `UiTheme::revision` and invalidates `HiFiRackEngine`'s FBO cache (`!IsCacheValid()`).
   - Verify runtime engine switching (between `HiFiRackEngine` and a test/secondary `IUiEngine`) preserves `GuiSessionState` (loaded album, current track, elapsed time, volume, active menu screen, file browser directory, and library filter).
3. **Existing Test Suite & Performance Preservation:**
   - Update `cd_brushed_metal_tests`, `cd_controls_widget_tests`, and `cd_display_model_tests` to use the new headers/APIs while preserving all existing behavioral assertions.
   - Verify that FBO background caching, pre-baked button grain UVs, precalculated 7-segment templates, and `SDL_WaitEventTimeout` idle sleeping from `doc/optimization_plan.md` remain intact (~0.0–0.2% idle CPU).

---

## 10. Risks & Design Trade-offs

- **Over-abstracting ImGui behind a retained-mode widget toolkit:**
  - *Mitigation:* `IUiEngine` intentionally operates at the **whole-UI / screen composition level** using Dear ImGui directly, rather than wrapping every button, label, and table in virtual OOP widget wrappers. Engines share pure C++ state (`GuiSessionState`) and `UiTheme` data, while keeping immediate-mode rendering fast and idiomatic.
- **Engine-specific theme tokens:**
  - *Mitigation:* The 4 semantic token groups (`ChassisTokens`, `ControlTokens`, `DisplayTokens`, `ContentTokens`) describe general audio-player concepts (surfaces/materials, tactile controls, time/level displays, and browser/catalog cards) usable by any audio player UI engine. If a future engine needs specialized parameters, `UiTheme` can carry an optional key-value extension map without polluting core structs.
- **Large diff merge conflicts if done in one commit:**
  - *Mitigation:* Executing Phases 1 through 5 sequentially allows each phase to land as a small, reviewable commit series where visuals and tests are verified at every step.
