#include "gui/theme/theme_registry.h"

#include <utility>

namespace mycds::gui {

UiTheme MakeDarkTheme() {
    UiTheme t;
    t.id = "dark";
    t.display_name = "Dark (Brushed Charcoal)";
    t.revision = 1;

    t.chassis = ChassisTokens{
        .metal = SurfaceMaterialParams{
            .base_luminance = 40.0f,
            .min_luminance = 10.0f,
            .max_luminance = 95.0f,
            .grain_contrast = 1.0f,
            .tint_r = 0.96f,
            .tint_g = 0.98f,
            .tint_b = 1.04f,
            .fallback_fill = IM_COL32(38, 39, 42, 255),
            .ambient_top = IM_COL32(255, 255, 255, 14),
            .ambient_bottom = IM_COL32(0, 0, 0, 22),
        },
        .window_clear_color = ImVec4(0.08f, 0.08f, 0.09f, 1.0f),
        .outer_chamfer = BevelColors{
            .top = IM_COL32(110, 115, 130, 210),
            .left = IM_COL32(70, 75, 85, 140),
            .bottom = IM_COL32(10, 10, 12, 220),
            .right = IM_COL32(14, 14, 16, 200),
        },
        .outer_chamfer_secondary = IM_COL32(65, 70, 80, 140),
        .outer_bottom_contact = IM_COL32(4, 4, 6, 255),
        .panel_recess_tint = IM_COL32(0, 0, 0, 32),
        .panel_bezel = IM_COL32(52, 54, 60, 255),
        .panel_top_highlight = IM_COL32(80, 85, 96, 180),
        .silkscreen_label = IM_COL32(140, 150, 165, 200),
        .divider_shadow = IM_COL32(18, 20, 24, 255),
        .divider_highlight = IM_COL32(65, 70, 80, 140),
        .resize_grip_dark = IM_COL32(10, 12, 14, 180),
        .resize_grip_light = IM_COL32(130, 138, 150, 110),
        .bolt_well_fill = IM_COL32(14, 14, 17, 240),
        .bolt_well_ring = IM_COL32(38, 40, 46, 180),
        .bolt_head_fill = IM_COL32(48, 50, 56, 255),
        .bolt_head_outer_ring = IM_COL32(75, 80, 92, 220),
        .bolt_head_inner_ring = IM_COL32(32, 33, 38, 180),
        .bolt_specular_arc = IM_COL32(160, 170, 190, 220),
        .bolt_shadow_arc = IM_COL32(18, 18, 22, 220),
        .bolt_hex_fill = IM_COL32(10, 10, 12, 255),
        .bolt_hex_outline = IM_COL32(24, 24, 28, 255),
        .bolt_hex_highlight = IM_COL32(80, 85, 95, 160),
        .screw_fill = IM_COL32(40, 40, 44, 255),
        .screw_ring = IM_COL32(70, 70, 76, 255),
        .screw_slot = IM_COL32(20, 20, 22, 255),
    };

    t.controls = ControlTokens{
        .socket_bg = IM_COL32(14, 15, 18, 255),
        .socket_inner_shadow = IM_COL32(6, 6, 8, 240),
        .socket_bezel_light = IM_COL32(46, 49, 56, 140),
        .button_face = StatefulColor{
            .normal = IM_COL32(74, 77, 84, 255),
            .hovered = IM_COL32(90, 94, 102, 255),
            .pressed = IM_COL32(56, 58, 64, 255),
            .active = IM_COL32(74, 77, 84, 255),
            .disabled = IM_COL32(62, 65, 72, 255),
        },
        .bevel_raised = BevelColors{
            .top = IM_COL32(165, 172, 188, 220),
            .left = IM_COL32(130, 136, 148, 180),
            .bottom = IM_COL32(22, 24, 28, 255),
            .right = IM_COL32(36, 38, 44, 190),
        },
        .bevel_depressed = BevelColors{
            .top = IM_COL32(16, 17, 20, 255),
            .left = IM_COL32(22, 24, 28, 220),
            .bottom = IM_COL32(135, 140, 155, 170),
            .right = IM_COL32(110, 115, 126, 140),
        },
        .icon_accent = StatefulColor{
            .normal = IM_COL32(0, 155, 190, 140),
            .hovered = IM_COL32(0, 230, 255, 210),
            .pressed = IM_COL32(180, 248, 255, 230),
            .active = IM_COL32(180, 248, 255, 230),
            .disabled = IM_COL32(90, 96, 106, 160),
        },
        .button_label = StatefulColor{
            .normal = IM_COL32(110, 210, 235, 235),
            .hovered = IM_COL32(0, 230, 255, 210),
            .pressed = IM_COL32(180, 248, 255, 230),
            .active = IM_COL32(180, 248, 255, 230),
            .disabled = IM_COL32(90, 96, 106, 160),
        },
        .label_etched_shadow = IM_COL32(8, 10, 14, 180),
        .icon_drop_shadow = IM_COL32(10, 14, 20, 80),
        .bloom_outer_bright = IM_COL32(0, 220, 255, 35),
        .bloom_outer_dim = IM_COL32(0, 180, 220, 20),
        .bloom_mid_bright = IM_COL32(0, 230, 255, 75),
        .bloom_mid_dim = IM_COL32(0, 190, 230, 45),
        .bloom_inner_bright = IM_COL32(60, 240, 255, 140),
        .bloom_inner_dim = IM_COL32(20, 195, 230, 80),
        .mini_led_well = IM_COL32(18, 20, 24, 255),
        .mini_led_off = IM_COL32(0, 50, 65, 200),
        .record_lens = StatefulColor{
            .normal = IM_COL32(195, 30, 25, 220),
            .hovered = IM_COL32(245, 50, 40, 240),
            .pressed = IM_COL32(255, 65, 55, 255),
            .active = IM_COL32(255, 65, 55, 255),
            .disabled = IM_COL32(85, 28, 26, 150),
        },
        .record_bloom = GlowColor{
            .lit_core = IM_COL32(255, 90, 80, 150),
            .lit_glow = IM_COL32(255, 50, 40, 80),
            .lit_highlight = IM_COL32(255, 200, 200, 180),
            .unlit = IM_COL32(220, 30, 25, 25),
        },
        .record_bezel_ring = IM_COL32(30, 32, 38, 200),
        .knob_drop_shadow = IM_COL32(0, 0, 0, 160),
        .knob_face = StatefulColor{
            .normal = IM_COL32(72, 75, 82, 255),
            .hovered = IM_COL32(84, 88, 96, 255),
            .pressed = IM_COL32(84, 88, 96, 255),
            .active = IM_COL32(84, 88, 96, 255),
            .disabled = IM_COL32(60, 62, 68, 255),
        },
        .knob_knurl_light = IM_COL32(130, 136, 146, 200),
        .knob_knurl_dark = IM_COL32(32, 34, 40, 220),
        .knob_groove_outer = IM_COL32(50, 52, 58, 160),
        .knob_groove_mid = IM_COL32(96, 100, 110, 120),
        .knob_groove_inner = IM_COL32(48, 50, 56, 180),
        .knob_cap_fill = IM_COL32(28, 29, 34, 255),
        .knob_cap_border = IM_COL32(16, 17, 20, 255),
        .knob_cap_highlight = IM_COL32(60, 64, 72, 180),
        .knob_tick_unlit = IM_COL32(50, 54, 62, 200),
        .knob_title_text = IM_COL32(185, 190, 205, 230),
        .knob_value_text = StatefulColor{
            .normal = IM_COL32(120, 130, 145, 210),
            .hovered = IM_COL32(0, 230, 255, 210),
            .pressed = IM_COL32(0, 230, 255, 210),
            .active = IM_COL32(0, 230, 255, 210),
            .disabled = IM_COL32(90, 96, 106, 160),
        },
    };

    t.display = DisplayTokens{
        .glass_bg = IM_COL32(10, 8, 7, 255),
        .glass_bezel = IM_COL32(18, 18, 20, 255),
        .glass_bottom_highlight = IM_COL32(60, 60, 65, 180),
        .glass_glare_top_left = IM_COL32(255, 255, 255, 16),
        .glass_glare_top_right = IM_COL32(255, 255, 255, 10),
        .primary_segment = GlowColor{
            .lit_core = IM_COL32(255, 175, 20, 255),
            .lit_glow = IM_COL32(255, 130, 0, 75),
            .lit_highlight = IM_COL32(255, 220, 120, 230),
            .unlit = IM_COL32(46, 22, 6, 210),
        },
        .record_segment = GlowColor{
            .lit_core = IM_COL32(255, 60, 50, 255),
            .lit_glow = IM_COL32(230, 40, 30, 85),
            .lit_highlight = IM_COL32(230, 70, 60, 220),
            .unlit = IM_COL32(46, 14, 12, 210),
        },
        .header_text = IM_COL32(200, 140, 50, 220),
        .muted_text = IM_COL32(180, 120, 45, 200),
        .divider_line_top = IM_COL32(50, 40, 30, 200),
        .divider_line_bottom = IM_COL32(60, 48, 34, 255),
        .tile_bg = IM_COL32(8, 16, 10, 200),
        .tile_border_unlit = IM_COL32(18, 30, 20, 180),
        .tile_border_ok = IM_COL32(30, 90, 45, 180),
        .tile_border_error = IM_COL32(110, 30, 25, 180),
        .tile_hover_ok = IM_COL32(120, 255, 150, 120),
        .tile_hover_error = IM_COL32(255, 120, 120, 140),
        .status_ok = GlowColor{
            .lit_core = IM_COL32(65, 255, 115, 255),
            .lit_glow = IM_COL32(35, 210, 75, 75),
            .lit_highlight = IM_COL32(190, 255, 215, 200),
            .unlit = IM_COL32(14, 42, 18, 220),
        },
        .status_error = GlowColor{
            .lit_core = IM_COL32(255, 60, 50, 255),
            .lit_glow = IM_COL32(230, 40, 30, 85),
            .lit_highlight = IM_COL32(255, 180, 170, 255),
            .unlit = IM_COL32(46, 14, 12, 210),
        },
        .progress_glow_outer = IM_COL32(255, 110, 0, 45),
        .progress_glow_inner = IM_COL32(255, 130, 0, 120),
        .progress_hover_fill = IM_COL32(180, 115, 20, 220),
        .progress_hover_outline = IM_COL32(255, 220, 120, 230),
        .vu_green = GlowColor{
            .lit_core = IM_COL32(65, 255, 115, 255),
            .lit_glow = IM_COL32(35, 210, 75, 80),
            .lit_highlight = IM_COL32(190, 255, 215, 200),
            .unlit = IM_COL32(12, 38, 16, 220),
        },
        .vu_yellow = GlowColor{
            .lit_core = IM_COL32(255, 225, 25, 255),
            .lit_glow = IM_COL32(230, 180, 0, 80),
            .lit_highlight = IM_COL32(255, 250, 180, 200),
            .unlit = IM_COL32(44, 38, 8, 220),
        },
        .vu_red = GlowColor{
            .lit_core = IM_COL32(255, 90, 90, 255),
            .lit_glow = IM_COL32(245, 65, 50, 95),
            .lit_highlight = IM_COL32(255, 145, 130, 120),
            .unlit = IM_COL32(52, 14, 12, 220),
        },
        .vu_led_well = IM_COL32(6, 6, 8, 255),
        .vu_led_unlit_border = IM_COL32(20, 20, 24, 180),
        .vu_scale_tick_normal = IM_COL32(110, 110, 116, 180),
        .vu_scale_text_normal = IM_COL32(130, 130, 136, 200),
        .vu_scale_tick_warn = IM_COL32(200, 180, 50, 180),
        .vu_scale_text_warn = IM_COL32(220, 200, 60, 210),
        .vu_scale_tick_clip = IM_COL32(220, 60, 50, 180),
        .vu_scale_text_clip = IM_COL32(230, 80, 70, 210),
        .vu_badge_bg = IM_COL32(18, 18, 22, 230),
        .vu_badge_border = IM_COL32(40, 40, 48, 220),
        .vu_peak_active_border = IM_COL32(255, 180, 170, 255),
        .vu_peak_active_text = IM_COL32(20, 10, 10, 255),
        .vu_peak_unlit_bg = IM_COL32(24, 10, 10, 220),
        .vu_peak_unlit_border = IM_COL32(40, 16, 16, 220),
        .vu_peak_unlit_text = IM_COL32(80, 30, 28, 200),
        .playlist_active_bg = IM_COL32(30, 160, 65, 45),
        .playlist_active_border = IM_COL32(50, 220, 95, 120),
        .playlist_hover_bg = IM_COL32(255, 175, 20, 30),
        .scrollbar_bg = ImVec4(0.04f, 0.04f, 0.05f, 0.60f),
        .scrollbar_grab = ImVec4(0.60f, 0.35f, 0.08f, 0.60f),
        .scrollbar_grab_hovered = ImVec4(0.90f, 0.55f, 0.12f, 0.80f),
        .scrollbar_grab_active = ImVec4(1.00f, 0.65f, 0.15f, 1.00f),
    };

    t.content = ContentTokens{
        .panel_child_bg = ImVec4(0.06f, 0.07f, 0.08f, 0.90f),
        .text_primary = ImVec4(0.89f, 0.91f, 0.95f, 1.00f),
        .text_secondary = ImVec4(0.75f, 0.79f, 0.85f, 1.00f),
        .text_disabled = ImVec4(0.51f, 0.54f, 0.59f, 1.00f),
        .text_section_header = ImVec4(0.78f, 0.82f, 0.88f, 1.00f),
        .text_accent = ImVec4(0.00f, 0.90f, 1.00f, 1.00f),
        .text_success = ImVec4(0.25f, 0.90f, 0.45f, 1.00f),
        .text_warning = ImVec4(0.85f, 0.65f, 0.25f, 1.00f),
        .text_error = ImVec4(1.00f, 0.38f, 0.35f, 1.00f),
        .search_match_highlight = IM_COL32(64, 230, 115, 255),
        .input_bg = ImVec4(0.08f, 0.11f, 0.14f, 1.00f),
        .input_bg_hovered = ImVec4(0.10f, 0.15f, 0.20f, 1.00f),
        .input_bg_active = ImVec4(0.12f, 0.18f, 0.25f, 1.00f),
        .input_border = ImVec4(0.18f, 0.72f, 0.95f, 0.85f),
        .card_bg = StatefulColor{
            .normal = IM_COL32(16, 18, 22, 220),
            .hovered = IM_COL32(24, 28, 34, 230),
            .pressed = IM_COL32(20, 30, 38, 240),
            .active = IM_COL32(20, 30, 38, 240),
            .disabled = IM_COL32(14, 16, 20, 180),
        },
        .card_border = StatefulColor{
            .normal = IM_COL32(48, 52, 60, 160),
            .hovered = IM_COL32(95, 115, 135, 180),
            .pressed = IM_COL32(0, 230, 255, 210),
            .active = IM_COL32(0, 230, 255, 210),
            .disabled = IM_COL32(36, 40, 46, 140),
        },
        .card_title = IM_COL32(226, 232, 242, 255),
        .card_subtitle = IM_COL32(150, 160, 175, 230),
        .card_meta = IM_COL32(130, 138, 150, 220),
        .cover_bg = IM_COL32(12, 14, 18, 255),
        .cover_border = IM_COL32(0, 180, 220, 140),
        .jewel_spine_bg = IM_COL32(24, 29, 36, 255),
        .jewel_spine_line = IM_COL32(70, 82, 96, 150),
        .disc_fill = StatefulColor{
            .normal = IM_COL32(36, 42, 52, 235),
            .hovered = IM_COL32(44, 54, 66, 240),
            .pressed = IM_COL32(36, 56, 68, 245),
            .active = IM_COL32(36, 56, 68, 245),
            .disabled = IM_COL32(22, 25, 30, 185),
        },
        .disc_rim = StatefulColor{
            .normal = IM_COL32(0, 195, 230, 210),
            .hovered = IM_COL32(0, 230, 255, 210),
            .pressed = IM_COL32(180, 248, 255, 230),
            .active = IM_COL32(180, 248, 255, 230),
            .disabled = IM_COL32(82, 90, 104, 130),
        },
        .disc_ring_mid = IM_COL32(0, 185, 220, 85),
        .disc_ring_inner = IM_COL32(130, 215, 235, 160),
        .disc_sheen = IM_COL32(140, 225, 245, 45),
        .disc_empty_fill = IM_COL32(22, 25, 30, 185),
        .disc_empty_rim = IM_COL32(82, 90, 104, 130),
        .drive_slot_bg = IM_COL32(10, 12, 15, 255),
        .drive_eject_fill = IM_COL32(44, 48, 56, 255),
        .drive_eject_border = IM_COL32(120, 128, 142, 160),
        .folder_fill = IM_COL32(62, 50, 24, 235),
        .folder_rim = StatefulColor{
            .normal = IM_COL32(230, 180, 72, 220),
            .hovered = IM_COL32(250, 205, 95, 240),
            .pressed = IM_COL32(180, 248, 255, 230),
            .active = IM_COL32(180, 248, 255, 230),
            .disabled = IM_COL32(110, 96, 62, 150),
        },
        .parent_folder_fill = IM_COL32(36, 52, 66, 235),
        .parent_folder_rim = StatefulColor{
            .normal = IM_COL32(100, 200, 235, 220),
            .hovered = IM_COL32(0, 230, 255, 210),
            .pressed = IM_COL32(180, 248, 255, 230),
            .active = IM_COL32(180, 248, 255, 230),
            .disabled = IM_COL32(72, 90, 106, 150),
        },
        .file_doc_fill = IM_COL32(28, 32, 38, 225),
        .file_doc_rim = StatefulColor{
            .normal = IM_COL32(130, 140, 155, 190),
            .hovered = IM_COL32(170, 182, 198, 220),
            .pressed = IM_COL32(180, 248, 255, 230),
            .active = IM_COL32(180, 248, 255, 230),
            .disabled = IM_COL32(82, 88, 98, 140),
        },
        .file_doc_lines = IM_COL32(120, 130, 145, 150),
    };

    t.imgui = ImGuiBaseColors{
        .use_light_preset = false,
        .text = ImVec4(1.00f, 1.00f, 1.00f, 1.00f),
        .text_disabled = ImVec4(0.50f, 0.50f, 0.50f, 1.00f),
        .popup_bg = ImVec4(0.08f, 0.08f, 0.08f, 0.94f),
        .border = ImVec4(0.43f, 0.43f, 0.50f, 0.50f),
        .frame_bg = ImVec4(0.16f, 0.29f, 0.48f, 0.54f),
        .frame_bg_hovered = ImVec4(0.26f, 0.59f, 0.98f, 0.40f),
        .frame_bg_active = ImVec4(0.26f, 0.59f, 0.98f, 0.67f),
        .check_mark = ImVec4(0.26f, 0.59f, 0.98f, 1.00f),
        .button = ImVec4(0.26f, 0.59f, 0.98f, 0.40f),
        .button_hovered = ImVec4(0.26f, 0.59f, 0.98f, 1.00f),
        .button_active = ImVec4(0.06f, 0.53f, 0.98f, 1.00f),
        .header = ImVec4(0.26f, 0.59f, 0.98f, 0.31f),
        .header_hovered = ImVec4(0.26f, 0.59f, 0.98f, 0.80f),
        .header_active = ImVec4(0.26f, 0.59f, 0.98f, 1.00f),
    };

    return t;
}

UiTheme MakeLightTheme() {
    UiTheme t;
    t.id = "light";
    t.display_name = "Light (Stainless Steel)";
    t.revision = 1;

    t.chassis = ChassisTokens{
        .metal = SurfaceMaterialParams{
            .base_luminance = 194.0f,
            .min_luminance = 150.0f,
            .max_luminance = 232.0f,
            .grain_contrast = 1.15f,
            .tint_r = 0.97f,
            .tint_g = 0.99f,
            .tint_b = 1.03f,
            .fallback_fill = IM_COL32(190, 195, 203, 255),
            .ambient_top = IM_COL32(255, 255, 255, 28),
            .ambient_bottom = IM_COL32(0, 0, 0, 18),
        },
        .window_clear_color = ImVec4(0.75f, 0.77f, 0.80f, 1.0f),
        .outer_chamfer = BevelColors{
            .top = IM_COL32(248, 250, 255, 240),
            .left = IM_COL32(236, 240, 248, 200),
            .bottom = IM_COL32(128, 134, 144, 210),
            .right = IM_COL32(118, 124, 136, 220),
        },
        .outer_chamfer_secondary = IM_COL32(226, 230, 238, 180),
        .outer_bottom_contact = IM_COL32(95, 102, 114, 255),
        .panel_recess_tint = IM_COL32(138, 144, 156, 36),
        .panel_bezel = IM_COL32(126, 132, 144, 255),
        .panel_top_highlight = IM_COL32(246, 249, 255, 220),
        .silkscreen_label = IM_COL32(62, 72, 88, 225),
        .divider_shadow = IM_COL32(122, 128, 140, 220),
        .divider_highlight = IM_COL32(244, 248, 255, 200),
        .resize_grip_dark = IM_COL32(95, 102, 116, 190),
        .resize_grip_light = IM_COL32(242, 246, 252, 180),
        .bolt_well_fill = IM_COL32(128, 134, 145, 220),
        .bolt_well_ring = IM_COL32(236, 240, 248, 180),
        .bolt_head_fill = IM_COL32(198, 204, 214, 255),
        .bolt_head_outer_ring = IM_COL32(246, 248, 252, 230),
        .bolt_head_inner_ring = IM_COL32(120, 128, 140, 190),
        .bolt_specular_arc = IM_COL32(252, 254, 255, 230),
        .bolt_shadow_arc = IM_COL32(100, 108, 120, 210),
        .bolt_hex_fill = IM_COL32(10, 10, 12, 255),
        .bolt_hex_outline = IM_COL32(24, 24, 28, 255),
        .bolt_hex_highlight = IM_COL32(80, 85, 95, 160),
        .screw_fill = IM_COL32(198, 204, 214, 255),
        .screw_ring = IM_COL32(126, 132, 144, 255),
        .screw_slot = IM_COL32(68, 74, 84, 255),
    };

    t.controls = ControlTokens{
        .socket_bg = IM_COL32(118, 124, 134, 255),
        .socket_inner_shadow = IM_COL32(72, 78, 88, 220),
        .socket_bezel_light = IM_COL32(238, 242, 248, 200),
        .button_face = StatefulColor{
            .normal = IM_COL32(204, 209, 218, 255),
            .hovered = IM_COL32(218, 223, 232, 255),
            .pressed = IM_COL32(174, 180, 190, 255),
            .active = IM_COL32(204, 209, 218, 255),
            .disabled = IM_COL32(190, 195, 204, 255),
        },
        .bevel_raised = BevelColors{
            .top = IM_COL32(248, 250, 255, 240),
            .left = IM_COL32(232, 236, 244, 210),
            .bottom = IM_COL32(106, 112, 124, 255),
            .right = IM_COL32(128, 134, 146, 220),
        },
        .bevel_depressed = BevelColors{
            .top = IM_COL32(96, 102, 114, 255),
            .left = IM_COL32(114, 120, 132, 220),
            .bottom = IM_COL32(236, 240, 248, 210),
            .right = IM_COL32(218, 222, 232, 180),
        },
        .icon_accent = StatefulColor{
            .normal = IM_COL32(36, 72, 128, 215),
            .hovered = IM_COL32(18, 118, 245, 240),
            .pressed = IM_COL32(0, 105, 235, 255),
            .active = IM_COL32(0, 105, 235, 255),
            .disabled = IM_COL32(130, 136, 148, 170),
        },
        .button_label = StatefulColor{
            .normal = IM_COL32(36, 72, 128, 215),
            .hovered = IM_COL32(18, 118, 245, 240),
            .pressed = IM_COL32(0, 105, 235, 255),
            .active = IM_COL32(0, 105, 235, 255),
            .disabled = IM_COL32(130, 136, 148, 170),
        },
        .label_etched_shadow = IM_COL32(250, 252, 255, 160),
        .icon_drop_shadow = IM_COL32(248, 250, 255, 140),
        .bloom_outer_bright = IM_COL32(30, 135, 255, 22),
        .bloom_outer_dim = IM_COL32(30, 135, 255, 10),
        .bloom_mid_bright = IM_COL32(30, 135, 255, 48),
        .bloom_mid_dim = IM_COL32(30, 135, 255, 20),
        .bloom_inner_bright = IM_COL32(45, 145, 255, 85),
        .bloom_inner_dim = IM_COL32(45, 145, 255, 35),
        .mini_led_well = IM_COL32(110, 118, 130, 255),
        .mini_led_off = IM_COL32(150, 158, 170, 220),
        .record_lens = StatefulColor{
            .normal = IM_COL32(195, 30, 25, 220),
            .hovered = IM_COL32(245, 50, 40, 240),
            .pressed = IM_COL32(255, 65, 55, 255),
            .active = IM_COL32(255, 65, 55, 255),
            .disabled = IM_COL32(120, 68, 66, 155),
        },
        .record_bloom = GlowColor{
            .lit_core = IM_COL32(255, 90, 80, 150),
            .lit_glow = IM_COL32(255, 50, 40, 80),
            .lit_highlight = IM_COL32(255, 200, 200, 180),
            .unlit = IM_COL32(220, 30, 25, 25),
        },
        .record_bezel_ring = IM_COL32(110, 118, 130, 210),
        .knob_drop_shadow = IM_COL32(80, 88, 100, 120),
        .knob_face = StatefulColor{
            .normal = IM_COL32(198, 204, 214, 255),
            .hovered = IM_COL32(214, 220, 230, 255),
            .pressed = IM_COL32(214, 220, 230, 255),
            .active = IM_COL32(214, 220, 230, 255),
            .disabled = IM_COL32(180, 186, 196, 255),
        },
        .knob_knurl_light = IM_COL32(236, 240, 248, 220),
        .knob_knurl_dark = IM_COL32(102, 110, 124, 220),
        .knob_groove_outer = IM_COL32(135, 142, 155, 160),
        .knob_groove_mid = IM_COL32(236, 240, 248, 160),
        .knob_groove_inner = IM_COL32(130, 138, 150, 180),
        .knob_cap_fill = IM_COL32(168, 174, 186, 255),
        .knob_cap_border = IM_COL32(105, 112, 124, 255),
        .knob_cap_highlight = IM_COL32(230, 235, 244, 200),
        .knob_tick_unlit = IM_COL32(118, 126, 138, 210),
        .knob_title_text = IM_COL32(34, 42, 56, 240),
        .knob_value_text = StatefulColor{
            .normal = IM_COL32(36, 72, 128, 215),
            .hovered = IM_COL32(18, 118, 245, 240),
            .pressed = IM_COL32(18, 118, 245, 240),
            .active = IM_COL32(18, 118, 245, 240),
            .disabled = IM_COL32(130, 136, 148, 170),
        },
    };

    t.display = DisplayTokens{
        .glass_bg = IM_COL32(8, 14, 24, 255),
        .glass_bezel = IM_COL32(110, 116, 128, 255),
        .glass_bottom_highlight = IM_COL32(236, 240, 248, 210),
        .glass_glare_top_left = IM_COL32(255, 255, 255, 16),
        .glass_glare_top_right = IM_COL32(255, 255, 255, 10),
        .primary_segment = GlowColor{
            .lit_core = IM_COL32(75, 185, 255, 255),
            .lit_glow = IM_COL32(30, 145, 255, 85),
            .lit_highlight = IM_COL32(140, 215, 255, 230),
            .unlit = IM_COL32(14, 34, 62, 210),
        },
        .record_segment = GlowColor{
            .lit_core = IM_COL32(255, 60, 50, 255),
            .lit_glow = IM_COL32(230, 40, 30, 85),
            .lit_highlight = IM_COL32(230, 70, 60, 220),
            .unlit = IM_COL32(46, 14, 12, 210),
        },
        .header_text = IM_COL32(105, 195, 255, 230),
        .muted_text = IM_COL32(85, 155, 220, 210),
        .divider_line_top = IM_COL32(28, 48, 76, 200),
        .divider_line_bottom = IM_COL32(34, 58, 92, 255),
        .tile_bg = IM_COL32(8, 16, 10, 200),
        .tile_border_unlit = IM_COL32(18, 30, 20, 180),
        .tile_border_ok = IM_COL32(30, 90, 45, 180),
        .tile_border_error = IM_COL32(110, 30, 25, 180),
        .tile_hover_ok = IM_COL32(120, 255, 150, 120),
        .tile_hover_error = IM_COL32(255, 120, 120, 140),
        .status_ok = GlowColor{
            .lit_core = IM_COL32(65, 255, 115, 255),
            .lit_glow = IM_COL32(35, 210, 75, 75),
            .lit_highlight = IM_COL32(190, 255, 215, 200),
            .unlit = IM_COL32(14, 42, 18, 220),
        },
        .status_error = GlowColor{
            .lit_core = IM_COL32(255, 60, 50, 255),
            .lit_glow = IM_COL32(230, 40, 30, 85),
            .lit_highlight = IM_COL32(255, 180, 170, 255),
            .unlit = IM_COL32(46, 14, 12, 210),
        },
        .progress_glow_outer = IM_COL32(30, 130, 255, 45),
        .progress_glow_inner = IM_COL32(45, 155, 255, 120),
        .progress_hover_fill = IM_COL32(55, 155, 235, 220),
        .progress_hover_outline = IM_COL32(140, 215, 255, 230),
        .vu_green = GlowColor{
            .lit_core = IM_COL32(65, 255, 115, 255),
            .lit_glow = IM_COL32(35, 210, 75, 80),
            .lit_highlight = IM_COL32(190, 255, 215, 200),
            .unlit = IM_COL32(12, 38, 16, 220),
        },
        .vu_yellow = GlowColor{
            .lit_core = IM_COL32(255, 225, 25, 255),
            .lit_glow = IM_COL32(230, 180, 0, 80),
            .lit_highlight = IM_COL32(255, 250, 180, 200),
            .unlit = IM_COL32(44, 38, 8, 220),
        },
        .vu_red = GlowColor{
            .lit_core = IM_COL32(255, 90, 90, 255),
            .lit_glow = IM_COL32(245, 65, 50, 95),
            .lit_highlight = IM_COL32(255, 145, 130, 120),
            .unlit = IM_COL32(52, 14, 12, 220),
        },
        .vu_led_well = IM_COL32(6, 6, 8, 255),
        .vu_led_unlit_border = IM_COL32(20, 20, 24, 180),
        .vu_scale_tick_normal = IM_COL32(110, 110, 116, 180),
        .vu_scale_text_normal = IM_COL32(130, 130, 136, 200),
        .vu_scale_tick_warn = IM_COL32(200, 180, 50, 180),
        .vu_scale_text_warn = IM_COL32(220, 200, 60, 210),
        .vu_scale_tick_clip = IM_COL32(220, 60, 50, 180),
        .vu_scale_text_clip = IM_COL32(230, 80, 70, 210),
        .vu_badge_bg = IM_COL32(18, 18, 22, 230),
        .vu_badge_border = IM_COL32(40, 40, 48, 220),
        .vu_peak_active_border = IM_COL32(255, 180, 170, 255),
        .vu_peak_active_text = IM_COL32(20, 10, 10, 255),
        .vu_peak_unlit_bg = IM_COL32(24, 10, 10, 220),
        .vu_peak_unlit_border = IM_COL32(40, 16, 16, 220),
        .vu_peak_unlit_text = IM_COL32(80, 30, 28, 200),
        .playlist_active_bg = IM_COL32(30, 160, 65, 45),
        .playlist_active_border = IM_COL32(50, 220, 95, 120),
        .playlist_hover_bg = IM_COL32(65, 165, 255, 36),
        .scrollbar_bg = ImVec4(0.04f, 0.04f, 0.05f, 0.60f),
        .scrollbar_grab = ImVec4(0.18f, 0.45f, 0.78f, 0.65f),
        .scrollbar_grab_hovered = ImVec4(0.25f, 0.58f, 0.95f, 0.85f),
        .scrollbar_grab_active = ImVec4(0.35f, 0.68f, 1.00f, 1.00f),
    };

    t.content = ContentTokens{
        .panel_child_bg = ImVec4(0.90f, 0.92f, 0.95f, 0.94f),
        .text_primary = ImVec4(0.10f, 0.12f, 0.16f, 1.00f),
        .text_secondary = ImVec4(0.16f, 0.20f, 0.28f, 1.00f),
        .text_disabled = ImVec4(0.32f, 0.36f, 0.44f, 1.00f),
        .text_section_header = ImVec4(0.14f, 0.18f, 0.26f, 1.00f),
        .text_accent = ImVec4(0.04f, 0.34f, 0.78f, 1.00f),
        .text_success = ImVec4(0.06f, 0.52f, 0.22f, 1.00f),
        .text_warning = ImVec4(0.68f, 0.44f, 0.04f, 1.00f),
        .text_error = ImVec4(0.78f, 0.16f, 0.14f, 1.00f),
        .search_match_highlight = IM_COL32(12, 145, 62, 255),
        .input_bg = ImVec4(0.97f, 0.98f, 1.00f, 1.00f),
        .input_bg_hovered = ImVec4(0.93f, 0.96f, 1.00f, 1.00f),
        .input_bg_active = ImVec4(1.00f, 1.00f, 1.00f, 1.00f),
        .input_border = ImVec4(0.10f, 0.46f, 0.90f, 0.85f),
        .card_bg = StatefulColor{
            .normal = IM_COL32(246, 248, 252, 240),
            .hovered = IM_COL32(236, 241, 248, 245),
            .pressed = IM_COL32(218, 234, 252, 245),
            .active = IM_COL32(218, 234, 252, 245),
            .disabled = IM_COL32(232, 236, 242, 210),
        },
        .card_border = StatefulColor{
            .normal = IM_COL32(174, 182, 196, 200),
            .hovered = IM_COL32(85, 145, 220, 210),
            .pressed = IM_COL32(18, 118, 245, 240),
            .active = IM_COL32(18, 118, 245, 240),
            .disabled = IM_COL32(184, 190, 202, 170),
        },
        .card_title = IM_COL32(28, 34, 46, 255),
        .card_subtitle = IM_COL32(78, 88, 104, 235),
        .card_meta = IM_COL32(96, 106, 122, 225),
        .cover_bg = IM_COL32(242, 245, 250, 255),
        .cover_border = IM_COL32(150, 162, 180, 220),
        .jewel_spine_bg = IM_COL32(218, 224, 234, 255),
        .jewel_spine_line = IM_COL32(168, 178, 194, 200),
        .disc_fill = StatefulColor{
            .normal = IM_COL32(228, 236, 245, 245),
            .hovered = IM_COL32(220, 232, 246, 248),
            .pressed = IM_COL32(204, 226, 248, 250),
            .active = IM_COL32(204, 226, 248, 250),
            .disabled = IM_COL32(216, 222, 232, 195),
        },
        .disc_rim = StatefulColor{
            .normal = IM_COL32(60, 135, 215, 220),
            .hovered = IM_COL32(18, 118, 245, 240),
            .pressed = IM_COL32(0, 105, 235, 255),
            .active = IM_COL32(0, 105, 235, 255),
            .disabled = IM_COL32(142, 152, 168, 170),
        },
        .disc_ring_mid = IM_COL32(90, 155, 220, 120),
        .disc_ring_inner = IM_COL32(65, 135, 210, 175),
        .disc_sheen = IM_COL32(255, 255, 255, 160),
        .disc_empty_fill = IM_COL32(216, 222, 232, 195),
        .disc_empty_rim = IM_COL32(142, 152, 168, 170),
        .drive_slot_bg = IM_COL32(64, 70, 82, 255),
        .drive_eject_fill = IM_COL32(174, 180, 192, 255),
        .drive_eject_border = IM_COL32(115, 124, 138, 200),
        .folder_fill = IM_COL32(248, 222, 152, 245),
        .folder_rim = StatefulColor{
            .normal = IM_COL32(168, 118, 28, 235),
            .hovered = IM_COL32(185, 130, 24, 255),
            .pressed = IM_COL32(0, 105, 235, 255),
            .active = IM_COL32(0, 105, 235, 255),
            .disabled = IM_COL32(165, 150, 120, 160),
        },
        .parent_folder_fill = IM_COL32(198, 222, 246, 245),
        .parent_folder_rim = StatefulColor{
            .normal = IM_COL32(48, 128, 210, 235),
            .hovered = IM_COL32(18, 118, 245, 240),
            .pressed = IM_COL32(0, 105, 235, 255),
            .active = IM_COL32(0, 105, 235, 255),
            .disabled = IM_COL32(130, 148, 168, 160),
        },
        .file_doc_fill = IM_COL32(236, 240, 247, 245),
        .file_doc_rim = StatefulColor{
            .normal = IM_COL32(118, 128, 144, 220),
            .hovered = IM_COL32(72, 118, 178, 235),
            .pressed = IM_COL32(0, 105, 235, 255),
            .active = IM_COL32(0, 105, 235, 255),
            .disabled = IM_COL32(158, 166, 178, 160),
        },
        .file_doc_lines = IM_COL32(138, 148, 164, 200),
    };

    t.imgui = ImGuiBaseColors{
        .use_light_preset = true,
        .text = ImVec4(0.10f, 0.12f, 0.16f, 1.00f),
        .text_disabled = ImVec4(0.32f, 0.36f, 0.44f, 1.00f),
        .popup_bg = ImVec4(0.91f, 0.93f, 0.96f, 0.98f),
        .border = ImVec4(0.56f, 0.60f, 0.68f, 0.85f),
        .frame_bg = ImVec4(0.84f, 0.87f, 0.91f, 0.95f),
        .frame_bg_hovered = ImVec4(0.76f, 0.83f, 0.92f, 1.00f),
        .frame_bg_active = ImVec4(0.66f, 0.77f, 0.91f, 1.00f),
        .check_mark = ImVec4(0.06f, 0.42f, 0.88f, 1.00f),
        .button = ImVec4(0.78f, 0.82f, 0.88f, 0.95f),
        .button_hovered = ImVec4(0.68f, 0.78f, 0.92f, 1.00f),
        .button_active = ImVec4(0.54f, 0.68f, 0.88f, 1.00f),
        .header = ImVec4(0.74f, 0.83f, 0.95f, 0.90f),
        .header_hovered = ImVec4(0.62f, 0.76f, 0.94f, 0.95f),
        .header_active = ImVec4(0.48f, 0.68f, 0.92f, 1.00f),
    };

    return t;
}

UiTheme MakeChampagneAmberTheme() {
    UiTheme t = MakeLightTheme();
    t.id = "champagne_amber";
    t.display_name = "Champagne & Amber";
    t.revision = 1;

    t.chassis.metal = SurfaceMaterialParams{
        .base_luminance = 202.0f,
        .min_luminance = 160.0f,
        .max_luminance = 238.0f,
        .grain_contrast = 1.10f,
        .tint_r = 1.04f,
        .tint_g = 1.00f,
        .tint_b = 0.91f,
        .fallback_fill = IM_COL32(204, 196, 178, 255),
        .ambient_top = IM_COL32(255, 250, 236, 30),
        .ambient_bottom = IM_COL32(36, 28, 16, 22),
    };
    t.chassis.window_clear_color = ImVec4(0.79f, 0.76f, 0.69f, 1.0f);
    t.chassis.outer_chamfer = BevelColors{
        .top = IM_COL32(252, 246, 230, 240),
        .left = IM_COL32(242, 235, 218, 205),
        .bottom = IM_COL32(138, 126, 102, 215),
        .right = IM_COL32(128, 116, 94, 220),
    };
    t.chassis.outer_chamfer_secondary = IM_COL32(232, 224, 206, 185);
    t.chassis.panel_recess_tint = IM_COL32(142, 130, 108, 38);
    t.chassis.panel_bezel = IM_COL32(132, 120, 98, 255);
    t.chassis.panel_top_highlight = IM_COL32(252, 246, 232, 220);
    t.chassis.silkscreen_label = IM_COL32(78, 62, 38, 230);

    t.controls.socket_bg = IM_COL32(124, 112, 92, 255);
    t.controls.button_face = StatefulColor{
        .normal = IM_COL32(214, 206, 188, 255),
        .hovered = IM_COL32(226, 218, 200, 255),
        .pressed = IM_COL32(186, 176, 156, 255),
        .active = IM_COL32(214, 206, 188, 255),
        .disabled = IM_COL32(198, 190, 174, 255),
    };
    t.controls.icon_accent = StatefulColor{
        .normal = IM_COL32(132, 72, 16, 225),
        .hovered = IM_COL32(196, 108, 14, 245),
        .pressed = IM_COL32(168, 86, 8, 255),
        .active = IM_COL32(168, 86, 8, 255),
        .disabled = IM_COL32(142, 132, 114, 175),
    };
    t.controls.button_label = t.controls.icon_accent;
    t.controls.bloom_outer_bright = IM_COL32(255, 165, 30, 28);
    t.controls.bloom_outer_dim = IM_COL32(255, 165, 30, 12);
    t.controls.bloom_mid_bright = IM_COL32(255, 170, 35, 56);
    t.controls.bloom_mid_dim = IM_COL32(255, 170, 35, 24);
    t.controls.bloom_inner_bright = IM_COL32(255, 185, 55, 92);
    t.controls.bloom_inner_dim = IM_COL32(255, 185, 55, 40);
    t.controls.knob_value_text = t.controls.icon_accent;

    t.display.glass_bg = IM_COL32(16, 12, 8, 255);
    t.display.primary_segment = GlowColor{
        .lit_core = IM_COL32(255, 180, 24, 255),
        .lit_glow = IM_COL32(255, 130, 0, 82),
        .lit_highlight = IM_COL32(255, 224, 128, 230),
        .unlit = IM_COL32(46, 22, 6, 210),
    };
    t.display.header_text = IM_COL32(224, 158, 56, 230);
    t.display.muted_text = IM_COL32(190, 132, 48, 210);
    t.display.divider_line_top = IM_COL32(58, 44, 28, 200);
    t.display.divider_line_bottom = IM_COL32(68, 52, 34, 255);
    t.display.progress_glow_outer = IM_COL32(255, 120, 12, 45);
    t.display.progress_glow_inner = IM_COL32(255, 145, 18, 120);
    t.display.progress_hover_fill = IM_COL32(192, 124, 24, 220);
    t.display.progress_hover_outline = IM_COL32(255, 224, 128, 230);
    t.display.playlist_hover_bg = IM_COL32(255, 180, 24, 34);
    t.display.scrollbar_grab = ImVec4(0.66f, 0.42f, 0.12f, 0.65f);
    t.display.scrollbar_grab_hovered = ImVec4(0.84f, 0.56f, 0.16f, 0.85f);
    t.display.scrollbar_grab_active = ImVec4(0.95f, 0.66f, 0.20f, 1.00f);

    t.content.panel_child_bg = ImVec4(0.94f, 0.92f, 0.87f, 0.95f);
    t.content.text_primary = ImVec4(0.16f, 0.12f, 0.08f, 1.00f);
    t.content.text_secondary = ImVec4(0.28f, 0.22f, 0.15f, 1.00f);
    t.content.text_section_header = ImVec4(0.22f, 0.16f, 0.10f, 1.00f);
    t.content.text_accent = ImVec4(0.62f, 0.34f, 0.04f, 1.00f);
    t.content.input_bg = ImVec4(0.99f, 0.97f, 0.93f, 1.00f);
    t.content.input_bg_hovered = ImVec4(0.97f, 0.94f, 0.88f, 1.00f);
    t.content.input_bg_active = ImVec4(1.00f, 0.99f, 0.96f, 1.00f);
    t.content.input_border = ImVec4(0.72f, 0.46f, 0.14f, 0.85f);
    t.content.card_border = StatefulColor{
        .normal = IM_COL32(186, 174, 152, 205),
        .hovered = IM_COL32(186, 128, 56, 215),
        .pressed = IM_COL32(196, 108, 14, 245),
        .active = IM_COL32(196, 108, 14, 245),
        .disabled = IM_COL32(196, 188, 172, 170),
    };

    t.imgui.check_mark = ImVec4(0.76f, 0.44f, 0.08f, 1.00f);
    t.imgui.header = ImVec4(0.86f, 0.78f, 0.64f, 0.90f);
    t.imgui.header_hovered = ImVec4(0.82f, 0.70f, 0.50f, 0.95f);
    t.imgui.header_active = ImVec4(0.76f, 0.62f, 0.38f, 1.00f);

    return t;
}

UiTheme MakePhosphorGreenTheme() {
    UiTheme t = MakeDarkTheme();
    t.id = "phosphor_green";
    t.display_name = "Phosphor Green";
    t.revision = 1;

    t.chassis.metal = SurfaceMaterialParams{
        .base_luminance = 34.0f,
        .min_luminance = 10.0f,
        .max_luminance = 82.0f,
        .grain_contrast = 1.05f,
        .tint_r = 0.92f,
        .tint_g = 1.04f,
        .tint_b = 0.94f,
        .fallback_fill = IM_COL32(31, 36, 32, 255),
        .ambient_top = IM_COL32(180, 255, 200, 12),
        .ambient_bottom = IM_COL32(0, 0, 0, 26),
    };
    t.chassis.window_clear_color = ImVec4(0.05f, 0.07f, 0.05f, 1.0f);

    t.controls.icon_accent = StatefulColor{
        .normal = IM_COL32(48, 186, 102, 165),
        .hovered = IM_COL32(72, 255, 138, 225),
        .pressed = IM_COL32(185, 255, 210, 240),
        .active = IM_COL32(185, 255, 210, 240),
        .disabled = IM_COL32(66, 86, 72, 160),
    };
    t.controls.button_label = StatefulColor{
        .normal = IM_COL32(118, 232, 156, 235),
        .hovered = IM_COL32(72, 255, 138, 225),
        .pressed = IM_COL32(185, 255, 210, 240),
        .active = IM_COL32(185, 255, 210, 240),
        .disabled = IM_COL32(66, 86, 72, 160),
    };
    t.controls.bloom_outer_bright = IM_COL32(40, 240, 110, 38);
    t.controls.bloom_outer_dim = IM_COL32(30, 195, 85, 20);
    t.controls.bloom_mid_bright = IM_COL32(55, 255, 125, 78);
    t.controls.bloom_mid_dim = IM_COL32(35, 205, 95, 44);
    t.controls.bloom_inner_bright = IM_COL32(110, 255, 160, 145);
    t.controls.bloom_inner_dim = IM_COL32(50, 220, 110, 82);
    t.controls.mini_led_off = IM_COL32(12, 48, 24, 200);
    t.controls.knob_value_text = StatefulColor{
        .normal = IM_COL32(112, 164, 128, 215),
        .hovered = IM_COL32(72, 255, 138, 225),
        .pressed = IM_COL32(72, 255, 138, 225),
        .active = IM_COL32(72, 255, 138, 225),
        .disabled = IM_COL32(66, 86, 72, 160),
    };

    t.display.glass_bg = IM_COL32(5, 12, 7, 255);
    t.display.primary_segment = GlowColor{
        .lit_core = IM_COL32(72, 255, 122, 255),
        .lit_glow = IM_COL32(32, 215, 78, 86),
        .lit_highlight = IM_COL32(192, 255, 210, 230),
        .unlit = IM_COL32(12, 38, 18, 215),
    };
    t.display.header_text = IM_COL32(96, 218, 130, 225);
    t.display.muted_text = IM_COL32(72, 168, 98, 205);
    t.display.divider_line_top = IM_COL32(22, 52, 30, 200);
    t.display.divider_line_bottom = IM_COL32(28, 66, 38, 255);
    t.display.progress_glow_outer = IM_COL32(35, 210, 85, 48);
    t.display.progress_glow_inner = IM_COL32(55, 235, 105, 125);
    t.display.progress_hover_fill = IM_COL32(42, 168, 76, 220);
    t.display.progress_hover_outline = IM_COL32(180, 255, 204, 230);
    t.display.playlist_hover_bg = IM_COL32(72, 255, 122, 28);
    t.display.scrollbar_grab = ImVec4(0.14f, 0.56f, 0.26f, 0.62f);
    t.display.scrollbar_grab_hovered = ImVec4(0.22f, 0.78f, 0.38f, 0.82f);
    t.display.scrollbar_grab_active = ImVec4(0.32f, 0.92f, 0.48f, 1.00f);

    t.content.panel_child_bg = ImVec4(0.04f, 0.07f, 0.05f, 0.92f);
    t.content.text_accent = ImVec4(0.28f, 0.98f, 0.52f, 1.00f);
    t.content.input_bg = ImVec4(0.06f, 0.11f, 0.07f, 1.00f);
    t.content.input_bg_hovered = ImVec4(0.08f, 0.15f, 0.10f, 1.00f);
    t.content.input_bg_active = ImVec4(0.10f, 0.19f, 0.12f, 1.00f);
    t.content.input_border = ImVec4(0.18f, 0.78f, 0.40f, 0.85f);
    t.content.card_border = StatefulColor{
        .normal = IM_COL32(40, 58, 46, 170),
        .hovered = IM_COL32(72, 138, 92, 195),
        .pressed = IM_COL32(72, 255, 138, 225),
        .active = IM_COL32(72, 255, 138, 225),
        .disabled = IM_COL32(32, 42, 36, 145),
    };
    t.content.cover_border = IM_COL32(42, 195, 98, 150);

    t.imgui.check_mark = ImVec4(0.24f, 0.92f, 0.46f, 1.00f);
    t.imgui.frame_bg = ImVec4(0.10f, 0.24f, 0.14f, 0.60f);
    t.imgui.frame_bg_hovered = ImVec4(0.16f, 0.38f, 0.22f, 0.55f);
    t.imgui.frame_bg_active = ImVec4(0.20f, 0.48f, 0.28f, 0.72f);
    t.imgui.button = ImVec4(0.14f, 0.34f, 0.20f, 0.55f);
    t.imgui.button_hovered = ImVec4(0.20f, 0.52f, 0.30f, 0.85f);
    t.imgui.button_active = ImVec4(0.16f, 0.62f, 0.34f, 1.00f);
    t.imgui.header = ImVec4(0.16f, 0.44f, 0.24f, 0.36f);
    t.imgui.header_hovered = ImVec4(0.22f, 0.62f, 0.34f, 0.78f);
    t.imgui.header_active = ImVec4(0.26f, 0.72f, 0.40f, 1.00f);

    return t;
}

void ApplyImGuiThemeColors(const UiTheme& theme) {
    if (ImGui::GetCurrentContext() == nullptr) {
        return;
    }

    if (theme.imgui.use_light_preset) {
        ImGui::StyleColorsLight();
    } else {
        ImGui::StyleColorsDark();
    }

    ImGuiStyle& style = ImGui::GetStyle();
    style.Colors[ImGuiCol_Text] = theme.imgui.text;
    style.Colors[ImGuiCol_TextDisabled] = theme.imgui.text_disabled;
    style.Colors[ImGuiCol_PopupBg] = theme.imgui.popup_bg;
    style.Colors[ImGuiCol_Border] = theme.imgui.border;
    style.Colors[ImGuiCol_FrameBg] = theme.imgui.frame_bg;
    style.Colors[ImGuiCol_FrameBgHovered] = theme.imgui.frame_bg_hovered;
    style.Colors[ImGuiCol_FrameBgActive] = theme.imgui.frame_bg_active;
    style.Colors[ImGuiCol_CheckMark] = theme.imgui.check_mark;
    style.Colors[ImGuiCol_Button] = theme.imgui.button;
    style.Colors[ImGuiCol_ButtonHovered] = theme.imgui.button_hovered;
    style.Colors[ImGuiCol_ButtonActive] = theme.imgui.button_active;
    style.Colors[ImGuiCol_Header] = theme.imgui.header;
    style.Colors[ImGuiCol_HeaderHovered] = theme.imgui.header_hovered;
    style.Colors[ImGuiCol_HeaderActive] = theme.imgui.header_active;
}

ThemeRegistry::ThemeRegistry() {
    register_theme(MakeDarkTheme());
    register_theme(MakeLightTheme());
    register_theme(MakeChampagneAmberTheme());
    register_theme(MakePhosphorGreenTheme());
}

void ThemeRegistry::register_theme(UiTheme theme) {
    for (auto& existing : themes_) {
        if (existing.id == theme.id) {
            theme.revision = existing.revision + 1;
            existing = std::move(theme);
            return;
        }
    }
    themes_.push_back(std::move(theme));
}

const UiTheme* ThemeRegistry::find_theme(std::string_view id) const noexcept {
    for (const auto& theme : themes_) {
        if (theme.id == id) {
            return &theme;
        }
    }
    return nullptr;
}

const UiTheme& ThemeRegistry::get_theme_or_default(std::string_view id) const noexcept {
    if (const UiTheme* found = find_theme(id)) {
        return *found;
    }
    return themes_.front();
}

const std::vector<UiTheme>& ThemeRegistry::themes() const noexcept {
    return themes_;
}

ThemeRegistry& GetThemeRegistry() {
    static ThemeRegistry s_registry;
    return s_registry;
}

} // namespace mycds::gui
