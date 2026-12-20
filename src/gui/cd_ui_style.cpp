#include "cd_ui_style.h"

#include <cmath>

#include "cd_brushed_metal.h"
#include "gui/theme/theme_registry.h"

namespace mycds::gui {

namespace {

AppTheme g_active_theme_kind = AppTheme::Dark;
thread_local const UiTheme* t_active_ui_theme = nullptr;
thread_local const CdBrushedMetal* t_active_brushed_metal = nullptr;

} // namespace

void SetActiveTheme(AppTheme theme) {
    g_active_theme_kind = theme;
    const char* id = (theme == AppTheme::Light) ? "light" : "dark";
    const UiTheme& ui_theme = GetThemeRegistry().get_theme_or_default(id);
    t_active_ui_theme = &ui_theme;
    ApplyImGuiThemeColors(ui_theme);
}

AppTheme GetActiveTheme() {
    return g_active_theme_kind;
}

void SetActiveUiTheme(const UiTheme* theme) {
    t_active_ui_theme = theme;
}

const UiTheme& GetActiveUiTheme() {
    if (t_active_ui_theme != nullptr) {
        return *t_active_ui_theme;
    }
    const char* id = (g_active_theme_kind == AppTheme::Light) ? "light" : "dark";
    return GetThemeRegistry().get_theme_or_default(id);
}

void SetActiveBrushedMetal(const CdBrushedMetal* metal) {
    t_active_brushed_metal = metal;
}

const CdBrushedMetal* GetActiveBrushedMetal() {
    return t_active_brushed_metal;
}

void DrawActivePanelChassis(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos,
                            const UiTheme& theme, float rounding) {
    if (!draw_list) {
        return;
    }
    if (t_active_brushed_metal != nullptr) {
        // RenderPanelChassis does not mutate state; cast away const to invoke the engine-owned helper.
        const_cast<CdBrushedMetal*>(t_active_brushed_metal)->RenderPanelChassis(
            draw_list, min_pos, max_pos, theme, rounding);
        return;
    }
    const auto& ch = theme.chassis;
    draw_list->AddRectFilled(min_pos, max_pos, ch.panel_recess_tint, rounding);
    draw_list->AddRect(min_pos, max_pos, ch.panel_bezel, rounding, 0, 1.5f);
    draw_list->AddLine(ImVec2(min_pos.x + rounding, min_pos.y),
                       ImVec2(max_pos.x - rounding, min_pos.y),
                       ch.panel_top_highlight, 1.0f);
}

void DrawHardwareButtonSocket(ImDrawList* draw_list, const ImVec2& socket_min, const ImVec2& socket_max,
                              const UiTheme& theme) {
    if (!draw_list) {
        return;
    }
    const auto& c = theme.controls;
    draw_list->AddRectFilled(socket_min, socket_max, c.socket_bg, 3.5f);
    draw_list->AddLine(ImVec2(socket_min.x, socket_min.y), ImVec2(socket_max.x, socket_min.y), c.socket_inner_shadow, 1.0f);
    draw_list->AddLine(ImVec2(socket_min.x, socket_min.y), ImVec2(socket_min.x, socket_max.y), c.socket_inner_shadow, 1.0f);
    draw_list->AddLine(ImVec2(socket_min.x, socket_max.y), ImVec2(socket_max.x, socket_max.y), c.socket_bezel_light, 1.0f);
    draw_list->AddLine(ImVec2(socket_max.x, socket_min.y), ImVec2(socket_max.x, socket_max.y), c.socket_bezel_light, 1.0f);
}

void DrawButtonBrushedFace(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos,
                           const WidgetState& state, const UiTheme& theme) {
    if (!draw_list) {
        return;
    }
    const auto& c = theme.controls;
    const ImU32 base_col = c.button_face.resolve(state);

    // Solid titanium/gunmetal button face
    draw_list->AddRectFilled(min_pos, max_pos, base_col, 2.5f);

    // Realistic brushed micro-hairlines: sample pre-baked grain texture in 1 quad
    if (t_active_brushed_metal != nullptr &&
        t_active_brushed_metal->IsInitialized() &&
        t_active_brushed_metal->GetButtonTextureId() != 0) {
        const float w = max_pos.x - min_pos.x;
        const float h = max_pos.y - min_pos.y;
        constexpr float grain_size = 64.0f;
        const float u0 = std::floor(min_pos.x * 0.5f) / grain_size;
        const float v0 = std::floor(min_pos.y) / grain_size;
        const float u1 = u0 + (w / grain_size);
        const float v1 = v0 + (h / grain_size);

        draw_list->AddImageRounded(
            t_active_brushed_metal->GetButtonTextureRef(),
            min_pos, max_pos,
            ImVec2(u0, v0), ImVec2(u1, v1),
            IM_COL32_WHITE, 2.5f
        );
    }

    // Overhead ambient gradient
    draw_list->AddRectFilledMultiColor(
        min_pos, max_pos,
        theme.chassis.metal.ambient_top,
        theme.chassis.metal.ambient_top,
        theme.chassis.metal.ambient_bottom,
        theme.chassis.metal.ambient_bottom
    );

    // Bevel edges
    const BevelColors& bevel = state.pressed ? c.bevel_depressed : c.bevel_raised;
    draw_list->AddLine(ImVec2(min_pos.x, min_pos.y), ImVec2(max_pos.x, min_pos.y), bevel.top, 1.2f);
    draw_list->AddLine(ImVec2(min_pos.x, min_pos.y), ImVec2(min_pos.x, max_pos.y), bevel.left, 1.0f);
    draw_list->AddLine(ImVec2(min_pos.x, max_pos.y - 1.0f), ImVec2(max_pos.x, max_pos.y - 1.0f), bevel.bottom, 1.2f);
    draw_list->AddLine(ImVec2(max_pos.x - 1.0f, min_pos.y), ImVec2(max_pos.x - 1.0f, max_pos.y), bevel.right, 1.0f);
}

void DrawChassisScrew(ImDrawList* draw_list, const ImVec2& pos, const UiTheme& theme) {
    if (!draw_list) {
        return;
    }
    const auto& ch = theme.chassis;
    draw_list->AddCircleFilled(pos, 3.0f, ch.screw_fill);
    draw_list->AddCircle(pos, 3.0f, ch.screw_ring, 10, 1.0f);
    draw_list->AddLine(ImVec2(pos.x - 1.8f, pos.y), ImVec2(pos.x + 1.8f, pos.y), ch.screw_slot, 1.0f);
}

void DrawDiffusedTriangle(ImDrawList* draw_list, const ImVec2& p1, const ImVec2& p2, const ImVec2& p3,
                          ImU32 core_col, bool is_bright, const UiTheme& theme) {
    if (!draw_list) {
        return;
    }
    const auto& c = theme.controls;

    const float cross = (p2.x - p1.x) * (p3.y - p2.y) - (p2.y - p1.y) * (p3.x - p2.x);
    const ImVec2 a = p1;
    const ImVec2 b = (cross < 0.0f) ? p3 : p2;
    const ImVec2 c_pt = (cross < 0.0f) ? p2 : p3;

    draw_list->AddTriangleFilled(ImVec2(a.x + 1.0f, a.y + 1.2f),
                                 ImVec2(b.x + 1.0f, b.y + 1.2f),
                                 ImVec2(c_pt.x + 1.0f, c_pt.y + 1.2f),
                                 c.icon_drop_shadow);

    const ImU32 bloom_outer = is_bright ? c.bloom_outer_bright : c.bloom_outer_dim;
    const ImU32 bloom_mid = is_bright ? c.bloom_mid_bright : c.bloom_mid_dim;
    const ImU32 bloom_inner = is_bright ? c.bloom_inner_bright : c.bloom_inner_dim;

    draw_list->AddTriangle(a, b, c_pt, bloom_outer, 3.5f);
    draw_list->AddTriangle(a, b, c_pt, bloom_mid, 2.0f);
    draw_list->AddTriangle(a, b, c_pt, bloom_inner, 1.0f);

    draw_list->AddTriangleFilled(a, b, c_pt, core_col);
}

void DrawDiffusedRect(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos, float rounding,
                      ImU32 core_col, bool is_bright, const UiTheme& theme) {
    if (!draw_list) {
        return;
    }
    const auto& c = theme.controls;

    draw_list->AddRectFilled(ImVec2(min_pos.x + 1.0f, min_pos.y + 1.2f),
                             ImVec2(max_pos.x + 1.0f, max_pos.y + 1.2f),
                             c.icon_drop_shadow, rounding);

    const ImU32 bloom_outer = is_bright ? c.bloom_outer_bright : c.bloom_outer_dim;
    const ImU32 bloom_mid = is_bright ? c.bloom_mid_bright : c.bloom_mid_dim;
    const ImU32 bloom_inner = is_bright ? c.bloom_inner_bright : c.bloom_inner_dim;

    draw_list->AddRect(min_pos, max_pos, bloom_outer, rounding, 0, 4.5f);
    draw_list->AddRect(min_pos, max_pos, bloom_mid, rounding, 0, 2.5f);
    draw_list->AddRect(min_pos, max_pos, bloom_inner, rounding, 0, 1.2f);

    draw_list->AddRectFilled(min_pos, max_pos, core_col, rounding);
}

void DrawDiffusedRectOutline(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos, float rounding,
                             ImU32 core_col, float core_thickness, bool is_bright, const UiTheme& theme) {
    if (!draw_list) {
        return;
    }
    const auto& c = theme.controls;

    draw_list->AddRect(ImVec2(min_pos.x + 1.0f, min_pos.y + 1.2f),
                       ImVec2(max_pos.x + 1.0f, max_pos.y + 1.2f),
                       c.icon_drop_shadow, rounding, 0, core_thickness);

    const ImU32 bloom_outer = is_bright ? c.bloom_outer_bright : c.bloom_outer_dim;
    const ImU32 bloom_mid = is_bright ? c.bloom_mid_bright : c.bloom_mid_dim;

    draw_list->AddRect(min_pos, max_pos, bloom_outer, rounding, 0, core_thickness + 3.6f);
    draw_list->AddRect(min_pos, max_pos, bloom_mid, rounding, 0, core_thickness + 1.6f);
    draw_list->AddRect(min_pos, max_pos, core_col, rounding, 0, core_thickness);
}

void DrawDiffusedLine(ImDrawList* draw_list, const ImVec2& p1, const ImVec2& p2,
                      ImU32 core_col, float core_thickness, bool is_bright, const UiTheme& theme) {
    if (!draw_list) {
        return;
    }
    const auto& c = theme.controls;

    draw_list->AddLine(ImVec2(p1.x + 1.0f, p1.y + 1.2f), ImVec2(p2.x + 1.0f, p2.y + 1.2f),
                       c.icon_drop_shadow, core_thickness);

    const ImU32 bloom_outer = is_bright ? c.bloom_outer_bright : c.bloom_outer_dim;
    const ImU32 bloom_mid = is_bright ? c.bloom_mid_bright : c.bloom_mid_dim;

    draw_list->AddLine(p1, p2, bloom_outer, core_thickness + 3.8f);
    draw_list->AddLine(p1, p2, bloom_mid, core_thickness + 1.8f);
    draw_list->AddLine(p1, p2, core_col, core_thickness);
}

void DrawHardwareButtonLabel(ImDrawList* draw_list, const char* label, const ImVec2& text_pos,
                             ImU32 text_col, bool is_active, bool is_bright,
                             const UiTheme& theme, float font_size) {
    if (!draw_list || !label) {
        return;
    }
    ImFont* font = ImGui::GetFont();
    const auto& c = theme.controls;

    // Subtle recessed drop shadow / etched highlight
    draw_list->AddText(font, font_size, ImVec2(text_pos.x + 1.0f, text_pos.y + 1.2f),
                       c.label_etched_shadow, label);

    // Soft backlight bloom for active/hovered states
    if (is_bright) {
        const ImU32 bloom_col = is_active ? c.bloom_mid_bright : c.bloom_outer_bright;
        draw_list->AddText(font, font_size, ImVec2(text_pos.x - 0.6f, text_pos.y), bloom_col, label);
        draw_list->AddText(font, font_size, ImVec2(text_pos.x + 1.2f, text_pos.y), bloom_col, label);
    }

    // Bold stroke: double-pass with slight horizontal offset
    draw_list->AddText(font, font_size, text_pos, text_col, label);
    draw_list->AddText(font, font_size, ImVec2(text_pos.x + 0.65f, text_pos.y), text_col, label);
}

bool RenderHardwareTextButton(const char* str_id, const char* label,
                              const ImVec2& pos, const ImVec2& size,
                              const UiTheme& theme,
                              bool is_active, bool enabled) {
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    const auto& c = theme.controls;

    ImGui::SetCursorScreenPos(pos);
    ImGui::InvisibleButton(str_id, size);
    const WidgetState state{
        .enabled = enabled,
        .hovered = enabled && ImGui::IsItemHovered(),
        .pressed = enabled && ImGui::IsItemActive(),
        .active = is_active,
    };

    const ImVec2 socket_min(pos.x - 2.0f, pos.y - 2.0f);
    const ImVec2 socket_max(pos.x + size.x + 2.0f, pos.y + size.y + 2.0f);
    DrawHardwareButtonSocket(draw_list, socket_min, socket_max, theme);

    const ImVec2 offset = state.pressed ? ImVec2(1.5f, 1.5f) : ImVec2(0.0f, 0.0f);
    const ImVec2 b_min(pos.x + offset.x, pos.y + offset.y);
    const ImVec2 b_max(pos.x + size.x + offset.x, pos.y + size.y + offset.y);

    DrawButtonBrushedFace(draw_list, b_min, b_max, state, theme);

    // Active indicator LED bar on the left edge of the button face
    if (is_active) {
        const ImVec2 bar_min(b_min.x + 6.0f, b_min.y + 8.0f);
        const ImVec2 bar_max(b_min.x + 10.0f, b_max.y - 8.0f);
        DrawDiffusedRect(draw_list, bar_min, bar_max, 1.5f, c.icon_accent.active, true, theme);
    }

    const ImU32 text_col = c.button_label.resolve(state);

    ImFont* font = ImGui::GetFont();
    constexpr float kBtnFontSize = 18.0f;
    const ImVec2 text_size = font->CalcTextSizeA(kBtnFontSize, 10000.0f, 0.0f, label);
    const ImVec2 text_pos(
        b_min.x + (size.x - text_size.x) * 0.5f,
        b_min.y + (size.y - text_size.y) * 0.5f
    );

    const bool is_bright = state.enabled && (state.active || state.hovered || state.pressed);
    DrawHardwareButtonLabel(draw_list, label, text_pos, text_col,
                            state.active, is_bright, theme, kBtnFontSize);

    return state.enabled && ImGui::IsItemClicked(ImGuiMouseButton_Left);
}

} // namespace mycds::gui
