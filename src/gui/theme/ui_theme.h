#pragma once

#include <cstdint>
#include <string>

#include "imgui.h"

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

    [[nodiscard]] constexpr bool operator==(const SurfaceMaterialParams& other) const noexcept {
        return base_luminance == other.base_luminance &&
               min_luminance == other.min_luminance &&
               max_luminance == other.max_luminance &&
               grain_contrast == other.grain_contrast &&
               tint_r == other.tint_r &&
               tint_g == other.tint_g &&
               tint_b == other.tint_b &&
               fallback_fill == other.fallback_fill &&
               ambient_top == other.ambient_top &&
               ambient_bottom == other.ambient_bottom;
    }

    [[nodiscard]] constexpr bool operator!=(const SurfaceMaterialParams& other) const noexcept {
        return !(*this == other);
    }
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
    std::string id;            // e.g. "dark", "light"
    std::string display_name;  // e.g. "Dark (Brushed Charcoal)"
    std::uint64_t revision{1}; // Incremented on reload so engines invalidate FBO/texture caches

    ChassisTokens chassis{};
    ControlTokens controls{};
    DisplayTokens display{};
    ContentTokens content{};
    ImGuiBaseColors imgui{};
};

} // namespace mycds::gui
