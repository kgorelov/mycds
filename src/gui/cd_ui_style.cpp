#include "cd_ui_style.h"

#include <cmath>

#include "cd_brushed_metal.h"

namespace mycds::gui {

namespace {

AppTheme g_active_theme = AppTheme::Dark;

constexpr UiThemePalette kDarkPalette{
    .socket_bg = kColSocketBg,
    .socket_inner_shadow = kColSocketInnerShadow,
    .socket_bezel_light = kColSocketBezelLight,
    .btn_metal_base = kColBtnMetalBase,
    .btn_metal_hover = kColBtnMetalHover,
    .btn_metal_active = kColBtnMetalActive,
    .bevel_top_light = kColBevelTopLight,
    .bevel_left_light = kColBevelLeftLight,
    .bevel_bottom_shadow = kColBevelBottomShadow,
    .bevel_right_shadow = kColBevelRightShadow,
    .bevel_depressed_top = kColBevelDepressedTop,
    .bevel_depressed_left = kColBevelDepressedLeft,
    .bevel_depressed_bottom = kColBevelDepressedBottom,
    .bevel_depressed_right = kColBevelDepressedRight,
    .accent_glow_core = kColCyanGlowCore,
    .accent_bright = kColCyanBright,
    .accent_muted = kColCyanMuted,
    .accent_disabled = IM_COL32(90, 96, 106, 160),
    .bloom_outer_bright = IM_COL32(0, 220, 255, 35),
    .bloom_outer_dim = IM_COL32(0, 180, 220, 20),
    .bloom_mid_bright = IM_COL32(0, 230, 255, 75),
    .bloom_mid_dim = IM_COL32(0, 190, 230, 45),
    .bloom_inner_bright = IM_COL32(60, 240, 255, 140),
    .bloom_inner_dim = IM_COL32(20, 195, 230, 80),
    .icon_shadow = IM_COL32(10, 14, 20, 80),
    .indicator_lit_core = IM_COL32(255, 175, 20, 255),
    .indicator_lit_glow = IM_COL32(255, 130, 0, 75),
    .indicator_unlit = IM_COL32(46, 22, 6, 210),
    .indicator_text = IM_COL32(200, 140, 50, 220),
    .indicator_muted = IM_COL32(180, 120, 45, 200),
    .glass_bg = IM_COL32(10, 8, 7, 255),
    .bezel_dark = IM_COL32(18, 18, 20, 255),
    .bezel_light = IM_COL32(50, 50, 54, 255),
    .chassis_frame = IM_COL32(28, 28, 32, 255),
    .screw_fill = IM_COL32(40, 40, 44, 255),
    .screw_ring = IM_COL32(70, 70, 76, 255),
    .screw_slot = IM_COL32(20, 20, 22, 255),
};

constexpr UiThemePalette kLightPalette{
    .socket_bg = IM_COL32(118, 124, 134, 255),
    .socket_inner_shadow = IM_COL32(72, 78, 88, 220),
    .socket_bezel_light = IM_COL32(238, 242, 248, 200),
    .btn_metal_base = IM_COL32(204, 209, 218, 255),
    .btn_metal_hover = IM_COL32(218, 223, 232, 255),
    .btn_metal_active = IM_COL32(174, 180, 190, 255),
    .bevel_top_light = IM_COL32(248, 250, 255, 240),
    .bevel_left_light = IM_COL32(232, 236, 244, 210),
    .bevel_bottom_shadow = IM_COL32(106, 112, 124, 255),
    .bevel_right_shadow = IM_COL32(128, 134, 146, 220),
    .bevel_depressed_top = IM_COL32(96, 102, 114, 255),
    .bevel_depressed_left = IM_COL32(114, 120, 132, 220),
    .bevel_depressed_bottom = IM_COL32(236, 240, 248, 210),
    .bevel_depressed_right = IM_COL32(218, 222, 232, 180),
    .accent_glow_core = IM_COL32(0, 105, 235, 255),
    .accent_bright = IM_COL32(18, 118, 245, 240),
    .accent_muted = IM_COL32(36, 72, 128, 215),
    .accent_disabled = IM_COL32(130, 136, 148, 170),
    .bloom_outer_bright = IM_COL32(30, 135, 255, 22),
    .bloom_outer_dim = IM_COL32(30, 135, 255, 10),
    .bloom_mid_bright = IM_COL32(30, 135, 255, 48),
    .bloom_mid_dim = IM_COL32(30, 135, 255, 20),
    .bloom_inner_bright = IM_COL32(45, 145, 255, 85),
    .bloom_inner_dim = IM_COL32(45, 145, 255, 35),
    .icon_shadow = IM_COL32(248, 250, 255, 140),
    .indicator_lit_core = IM_COL32(75, 185, 255, 255),
    .indicator_lit_glow = IM_COL32(30, 145, 255, 85),
    .indicator_unlit = IM_COL32(14, 34, 62, 210),
    .indicator_text = IM_COL32(105, 195, 255, 230),
    .indicator_muted = IM_COL32(85, 155, 220, 210),
    .glass_bg = IM_COL32(8, 14, 24, 255),
    .bezel_dark = IM_COL32(110, 116, 128, 255),
    .bezel_light = IM_COL32(242, 246, 252, 255),
    .chassis_frame = IM_COL32(182, 188, 198, 255),
    .screw_fill = IM_COL32(198, 204, 214, 255),
    .screw_ring = IM_COL32(126, 132, 144, 255),
    .screw_slot = IM_COL32(68, 74, 84, 255),
};

} // namespace

void SetActiveTheme(AppTheme theme) {
    g_active_theme = theme;
    GetBrushedMetal().SetLightTheme(theme == AppTheme::Light);

    if (ImGui::GetCurrentContext() != nullptr) {
        if (theme == AppTheme::Light) {
            ImGui::StyleColorsLight();
            ImGuiStyle& style = ImGui::GetStyle();
            style.Colors[ImGuiCol_Text] = ImVec4(0.10f, 0.12f, 0.16f, 1.0f);
            style.Colors[ImGuiCol_TextDisabled] = ImVec4(0.32f, 0.36f, 0.44f, 1.0f);
            style.Colors[ImGuiCol_FrameBg] = ImVec4(0.84f, 0.87f, 0.91f, 0.95f);
            style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.76f, 0.83f, 0.92f, 1.0f);
            style.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.66f, 0.77f, 0.91f, 1.0f);
            style.Colors[ImGuiCol_CheckMark] = ImVec4(0.06f, 0.42f, 0.88f, 1.0f);
            style.Colors[ImGuiCol_Button] = ImVec4(0.78f, 0.82f, 0.88f, 0.95f);
            style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.68f, 0.78f, 0.92f, 1.0f);
            style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.54f, 0.68f, 0.88f, 1.0f);
            style.Colors[ImGuiCol_Header] = ImVec4(0.74f, 0.83f, 0.95f, 0.90f);
            style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.62f, 0.76f, 0.94f, 0.95f);
            style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.48f, 0.68f, 0.92f, 1.0f);
            style.Colors[ImGuiCol_PopupBg] = ImVec4(0.91f, 0.93f, 0.96f, 0.98f);
            style.Colors[ImGuiCol_Border] = ImVec4(0.56f, 0.60f, 0.68f, 0.85f);
        } else {
            ImGui::StyleColorsDark();
        }
    }
}

AppTheme GetActiveTheme() {
    return g_active_theme;
}

bool IsLightTheme() {
    return g_active_theme == AppTheme::Light;
}

const UiThemePalette& GetThemePalette() {
    return (g_active_theme == AppTheme::Light) ? kLightPalette : kDarkPalette;
}

void DrawHardwareButtonSocket(ImDrawList* draw_list, const ImVec2& socket_min, const ImVec2& socket_max) {
    if (!draw_list) {
        return;
    }
    const auto& pal = GetThemePalette();
    draw_list->AddRectFilled(socket_min, socket_max, pal.socket_bg, 3.5f);
    draw_list->AddLine(ImVec2(socket_min.x, socket_min.y), ImVec2(socket_max.x, socket_min.y), pal.socket_inner_shadow, 1.0f);
    draw_list->AddLine(ImVec2(socket_min.x, socket_min.y), ImVec2(socket_min.x, socket_max.y), pal.socket_inner_shadow, 1.0f);
    draw_list->AddLine(ImVec2(socket_min.x, socket_max.y), ImVec2(socket_max.x, socket_max.y), pal.socket_bezel_light, 1.0f);
    draw_list->AddLine(ImVec2(socket_max.x, socket_min.y), ImVec2(socket_max.x, socket_max.y), pal.socket_bezel_light, 1.0f);
}

void DrawButtonBrushedFace(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos,
                           bool hovered, bool pressed) {
    if (!draw_list) {
        return;
    }
    const auto& pal = GetThemePalette();
    const ImU32 base_col = pressed ? pal.btn_metal_active : (hovered ? pal.btn_metal_hover : pal.btn_metal_base);

    // Solid titanium/gunmetal button face
    draw_list->AddRectFilled(min_pos, max_pos, base_col, 2.5f);

    // Realistic brushed titanium micro-hairlines: Sample pre-baked grain texture in 1 quad
    if (GetBrushedMetal().IsInitialized() && GetBrushedMetal().GetButtonTextureId() != 0) {
        const float w = max_pos.x - min_pos.x;
        const float h = max_pos.y - min_pos.y;
        constexpr float grain_size = 64.0f;
        const float u0 = std::floor(min_pos.x * 0.5f) / grain_size;
        const float v0 = std::floor(min_pos.y) / grain_size;
        const float u1 = u0 + (w / grain_size);
        const float v1 = v0 + (h / grain_size);

        draw_list->AddImageRounded(
            GetBrushedMetal().GetButtonTextureRef(),
            min_pos, max_pos,
            ImVec2(u0, v0), ImVec2(u1, v1),
            IM_COL32_WHITE, 2.5f
        );
    }

    // Overhead ambient gradient
    draw_list->AddRectFilledMultiColor(
        min_pos, max_pos,
        IM_COL32(255, 255, 255, 14),
        IM_COL32(255, 255, 255, 14),
        IM_COL32(0, 0, 0, 24),
        IM_COL32(0, 0, 0, 24)
    );

    // Bevel edges
    if (!pressed) {
        draw_list->AddLine(ImVec2(min_pos.x, min_pos.y), ImVec2(max_pos.x, min_pos.y), pal.bevel_top_light, 1.2f);
        draw_list->AddLine(ImVec2(min_pos.x, min_pos.y), ImVec2(min_pos.x, max_pos.y), pal.bevel_left_light, 1.0f);
        draw_list->AddLine(ImVec2(min_pos.x, max_pos.y - 1.0f), ImVec2(max_pos.x, max_pos.y - 1.0f), pal.bevel_bottom_shadow, 1.2f);
        draw_list->AddLine(ImVec2(max_pos.x - 1.0f, min_pos.y), ImVec2(max_pos.x - 1.0f, max_pos.y), pal.bevel_right_shadow, 1.0f);
    } else {
        draw_list->AddLine(ImVec2(min_pos.x, min_pos.y), ImVec2(max_pos.x, min_pos.y), pal.bevel_depressed_top, 1.2f);
        draw_list->AddLine(ImVec2(min_pos.x, min_pos.y), ImVec2(min_pos.x, max_pos.y), pal.bevel_depressed_left, 1.0f);
        draw_list->AddLine(ImVec2(min_pos.x, max_pos.y - 1.0f), ImVec2(max_pos.x, max_pos.y - 1.0f), pal.bevel_depressed_bottom, 1.2f);
        draw_list->AddLine(ImVec2(max_pos.x - 1.0f, min_pos.y), ImVec2(max_pos.x - 1.0f, max_pos.y), pal.bevel_depressed_right, 1.0f);
    }
}

void DrawChassisScrew(ImDrawList* draw_list, const ImVec2& pos) {
    if (!draw_list) {
        return;
    }
    const auto& pal = GetThemePalette();
    draw_list->AddCircleFilled(pos, 3.0f, pal.screw_fill);
    draw_list->AddCircle(pos, 3.0f, pal.screw_ring, 10, 1.0f);
    draw_list->AddLine(ImVec2(pos.x - 1.8f, pos.y), ImVec2(pos.x + 1.8f, pos.y), pal.screw_slot, 1.0f);
}

void DrawDiffusedTriangle(ImDrawList* draw_list, const ImVec2& p1, const ImVec2& p2, const ImVec2& p3,
                          ImU32 core_col, bool is_bright) {
    if (!draw_list) {
        return;
    }
    const auto& pal = GetThemePalette();

    const float cross = (p2.x - p1.x) * (p3.y - p2.y) - (p2.y - p1.y) * (p3.x - p2.x);
    const ImVec2 a = p1;
    const ImVec2 b = (cross < 0.0f) ? p3 : p2;
    const ImVec2 c = (cross < 0.0f) ? p2 : p3;

    draw_list->AddTriangleFilled(ImVec2(a.x + 1.0f, a.y + 1.2f),
                                 ImVec2(b.x + 1.0f, b.y + 1.2f),
                                 ImVec2(c.x + 1.0f, c.y + 1.2f),
                                 pal.icon_shadow);

    const ImU32 bloom_outer = is_bright ? pal.bloom_outer_bright : pal.bloom_outer_dim;
    const ImU32 bloom_mid = is_bright ? pal.bloom_mid_bright : pal.bloom_mid_dim;
    const ImU32 bloom_inner = is_bright ? pal.bloom_inner_bright : pal.bloom_inner_dim;

    draw_list->AddTriangle(a, b, c, bloom_outer, 3.5f);
    draw_list->AddTriangle(a, b, c, bloom_mid, 2.0f);
    draw_list->AddTriangle(a, b, c, bloom_inner, 1.0f);

    draw_list->AddTriangleFilled(a, b, c, core_col);
}

void DrawDiffusedRect(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos, float rounding,
                      ImU32 core_col, bool is_bright) {
    if (!draw_list) {
        return;
    }
    const auto& pal = GetThemePalette();

    draw_list->AddRectFilled(ImVec2(min_pos.x + 1.0f, min_pos.y + 1.2f),
                             ImVec2(max_pos.x + 1.0f, max_pos.y + 1.2f),
                             pal.icon_shadow, rounding);

    const ImU32 bloom_outer = is_bright ? pal.bloom_outer_bright : pal.bloom_outer_dim;
    const ImU32 bloom_mid = is_bright ? pal.bloom_mid_bright : pal.bloom_mid_dim;
    const ImU32 bloom_inner = is_bright ? pal.bloom_inner_bright : pal.bloom_inner_dim;

    draw_list->AddRect(min_pos, max_pos, bloom_outer, rounding, 0, 4.5f);
    draw_list->AddRect(min_pos, max_pos, bloom_mid, rounding, 0, 2.5f);
    draw_list->AddRect(min_pos, max_pos, bloom_inner, rounding, 0, 1.2f);

    draw_list->AddRectFilled(min_pos, max_pos, core_col, rounding);
}

void DrawDiffusedRectOutline(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos, float rounding,
                             ImU32 core_col, float core_thickness, bool is_bright) {
    if (!draw_list) {
        return;
    }
    const auto& pal = GetThemePalette();

    draw_list->AddRect(ImVec2(min_pos.x + 1.0f, min_pos.y + 1.2f),
                       ImVec2(max_pos.x + 1.0f, max_pos.y + 1.2f),
                       pal.icon_shadow, rounding, 0, core_thickness);

    const ImU32 bloom_outer = is_bright ? pal.bloom_outer_bright : pal.bloom_outer_dim;
    const ImU32 bloom_mid = is_bright ? pal.bloom_mid_bright : pal.bloom_mid_dim;

    draw_list->AddRect(min_pos, max_pos, bloom_outer, rounding, 0, core_thickness + 3.6f);
    draw_list->AddRect(min_pos, max_pos, bloom_mid, rounding, 0, core_thickness + 1.6f);
    draw_list->AddRect(min_pos, max_pos, core_col, rounding, 0, core_thickness);
}

void DrawDiffusedLine(ImDrawList* draw_list, const ImVec2& p1, const ImVec2& p2,
                      ImU32 core_col, float core_thickness, bool is_bright) {
    if (!draw_list) {
        return;
    }
    const auto& pal = GetThemePalette();

    draw_list->AddLine(ImVec2(p1.x + 1.0f, p1.y + 1.2f), ImVec2(p2.x + 1.0f, p2.y + 1.2f),
                       pal.icon_shadow, core_thickness);

    const ImU32 bloom_outer = is_bright ? pal.bloom_outer_bright : pal.bloom_outer_dim;
    const ImU32 bloom_mid = is_bright ? pal.bloom_mid_bright : pal.bloom_mid_dim;

    draw_list->AddLine(p1, p2, bloom_outer, core_thickness + 3.8f);
    draw_list->AddLine(p1, p2, bloom_mid, core_thickness + 1.8f);
    draw_list->AddLine(p1, p2, core_col, core_thickness);
}

void DrawHardwareButtonLabel(ImDrawList* draw_list, const char* label, const ImVec2& text_pos,
                             ImU32 text_col, bool is_active, bool is_bright,
                             float font_size) {
    if (!draw_list || !label) {
        return;
    }
    ImFont* font = ImGui::GetFont();
    const auto& pal = GetThemePalette();

    // Subtle recessed drop shadow / etched highlight
    draw_list->AddText(font, font_size, ImVec2(text_pos.x + 1.0f, text_pos.y + 1.2f),
                       IsLightTheme() ? IM_COL32(250, 252, 255, 160) : IM_COL32(8, 10, 14, 180), label);

    // Soft backlight bloom for active/hovered states
    if (is_bright) {
        const ImU32 bloom_col = is_active ? pal.bloom_mid_bright : pal.bloom_outer_bright;
        draw_list->AddText(font, font_size, ImVec2(text_pos.x - 0.6f, text_pos.y), bloom_col, label);
        draw_list->AddText(font, font_size, ImVec2(text_pos.x + 1.2f, text_pos.y), bloom_col, label);
    }

    // Bold stroke: double-pass with slight horizontal offset
    draw_list->AddText(font, font_size, text_pos, text_col, label);
    draw_list->AddText(font, font_size, ImVec2(text_pos.x + 0.65f, text_pos.y), text_col, label);
}

bool RenderHardwareTextButton(const char* str_id, const char* label,
                              const ImVec2& pos, const ImVec2& size,
                              bool is_active, bool enabled) {
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    const auto& pal = GetThemePalette();

    ImGui::SetCursorScreenPos(pos);
    ImGui::InvisibleButton(str_id, size);
    const bool hovered = enabled && ImGui::IsItemHovered();
    const bool pressed = enabled && ImGui::IsItemActive();

    const ImVec2 socket_min(pos.x - 2.0f, pos.y - 2.0f);
    const ImVec2 socket_max(pos.x + size.x + 2.0f, pos.y + size.y + 2.0f);
    DrawHardwareButtonSocket(draw_list, socket_min, socket_max);

    const ImVec2 offset = pressed ? ImVec2(1.5f, 1.5f) : ImVec2(0.0f, 0.0f);
    const ImVec2 b_min(pos.x + offset.x, pos.y + offset.y);
    const ImVec2 b_max(pos.x + size.x + offset.x, pos.y + size.y + offset.y);

    DrawButtonBrushedFace(draw_list, b_min, b_max, hovered, pressed);

    // Active indicator LED bar on the left edge of the button face
    if (is_active) {
        const ImVec2 bar_min(b_min.x + 6.0f, b_min.y + 8.0f);
        const ImVec2 bar_max(b_min.x + 10.0f, b_max.y - 8.0f);
        DrawDiffusedRect(draw_list, bar_min, bar_max, 1.5f, pal.accent_glow_core, true);
    }

    const ImU32 text_col = !enabled
        ? pal.accent_disabled
        : ((is_active || pressed)
            ? pal.accent_glow_core
            : (hovered ? pal.accent_bright : (IsLightTheme() ? pal.accent_muted : IM_COL32(110, 210, 235, 235))));

    ImFont* font = ImGui::GetFont();
    constexpr float kBtnFontSize = 18.0f;
    const ImVec2 text_size = font->CalcTextSizeA(kBtnFontSize, 10000.0f, 0.0f, label);
    const ImVec2 text_pos(
        b_min.x + (size.x - text_size.x) * 0.5f,
        b_min.y + (size.y - text_size.y) * 0.5f
    );

    DrawHardwareButtonLabel(draw_list, label, text_pos, text_col,
                            is_active, enabled && (is_active || hovered || pressed),
                            kBtnFontSize);

    return enabled && ImGui::IsItemClicked(ImGuiMouseButton_Left);
}

} // namespace mycds::gui
