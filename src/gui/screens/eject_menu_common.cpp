#include "gui/screens/eject_menu_common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "gui/cd_ui_style.h"
#include "gui/eject_menu_state.h"

namespace mycds::gui {

ScopedSearchBarStyle::ScopedSearchBarStyle(const UiTheme& theme) {
    const auto& content = theme.content;
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.5f);
    ImGui::PushStyleColor(ImGuiCol_Border, content.input_border);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, content.input_bg);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, content.input_bg_hovered);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, content.input_bg_active);
}

ScopedSearchBarStyle::~ScopedSearchBarStyle() {
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(1);
}

void DrawCornerScrews(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos,
                      const UiTheme& theme) {
    DrawChassisScrew(draw_list, ImVec2(min_pos.x + 10.0f, min_pos.y + 10.0f), theme);
    DrawChassisScrew(draw_list, ImVec2(max_pos.x - 10.0f, min_pos.y + 10.0f), theme);
    DrawChassisScrew(draw_list, ImVec2(min_pos.x + 10.0f, max_pos.y - 10.0f), theme);
    DrawChassisScrew(draw_list, ImVec2(max_pos.x - 10.0f, max_pos.y - 10.0f), theme);
}

std::string FormatDurationMmSs(int total_seconds) {
    const int mins = std::max(0, total_seconds) / 60;
    const int secs = std::max(0, total_seconds) % 60;
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", mins, secs);
    return std::string(buf);
}

std::string FormatFileSize(std::uintmax_t bytes) {
    char buf[32];
    if (bytes < 1024) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024 * 1024) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    return std::string(buf);
}

std::string EllipsizeText(ImFont* font, float font_size, const std::string& text, float max_width) {
    if (!font || text.empty() || max_width <= 0.0f) {
        return text;
    }
    if (font->CalcTextSizeA(font_size, 10000.0f, 0.0f, text.c_str()).x <= max_width) {
        return text;
    }
    const char* ellipsis = "...";
    const float ellipsis_w = font->CalcTextSizeA(font_size, 10000.0f, 0.0f, ellipsis).x;
    if (ellipsis_w >= max_width) {
        return ellipsis;
    }

    std::size_t len = text.size();
    while (len > 0) {
        const std::string candidate = text.substr(0, len) + ellipsis;
        if (font->CalcTextSizeA(font_size, 10000.0f, 0.0f, candidate.c_str()).x <= max_width) {
            return candidate;
        }
        --len;
    }
    return ellipsis;
}

void DrawCenteredText(ImDrawList* draw_list, ImFont* font, float font_size,
                      float box_x, float box_w, float y, ImU32 col, const std::string& text) {
    if (!draw_list || !font || text.empty()) {
        return;
    }
    const std::string fitted = EllipsizeText(font, font_size, text, box_w);
    const ImVec2 sz = font->CalcTextSizeA(font_size, 10000.0f, 0.0f, fitted.c_str());
    const float x = box_x + std::max(0.0f, (box_w - sz.x) * 0.5f);
    draw_list->AddText(font, font_size, ImVec2(x, y), col, fitted.c_str());
}

void DrawHighlightedText(ImDrawList* draw_list,
                         ImVec2& pos,
                         const std::string& text,
                         const std::string& query_lower,
                         ImU32 normal_col,
                         ImU32 highlight_col) {
    if (text.empty()) {
        return;
    }

    auto draw_span = [&](std::size_t start, std::size_t len, ImU32 col) {
        if (len == 0) {
            return;
        }
        const char* begin = text.data() + start;
        const char* end = begin + len;
        draw_list->AddText(pos, col, begin, end);
        pos.x += ImGui::CalcTextSize(begin, end).x;
    };

    if (query_lower.empty()) {
        draw_span(0, text.size(), normal_col);
        return;
    }

    const std::string text_lower = to_lower_utf8(text);
    std::size_t cursor = 0;
    while (cursor < text.size()) {
        const std::size_t match_pos = text_lower.find(query_lower, cursor);
        if (match_pos == std::string::npos) {
            draw_span(cursor, text.size() - cursor, normal_col);
            break;
        }
        draw_span(cursor, match_pos - cursor, normal_col);
        draw_span(match_pos, query_lower.size(), highlight_col);
        cursor = match_pos + query_lower.size();
    }
}

void DrawNavButtonIcon(ImDrawList* draw_list, const ImVec2& center, NavButtonIcon icon,
                       ImU32 col, bool is_bright, const UiTheme& theme) {
    if (!draw_list) {
        return;
    }
    const float t = 1.8f;
    switch (icon) {
        case NavButtonIcon::Home:
            DrawDiffusedLine(draw_list, ImVec2(center.x - 8.5f, center.y - 0.5f),
                             ImVec2(center.x, center.y - 8.0f), col, t, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x, center.y - 8.0f),
                             ImVec2(center.x + 8.5f, center.y - 0.5f), col, t, is_bright, theme);
            DrawDiffusedRectOutline(draw_list, ImVec2(center.x - 5.5f, center.y - 0.5f),
                                    ImVec2(center.x + 5.5f, center.y + 7.5f), 1.0f, col, 1.5f, is_bright, theme);
            break;
        case NavButtonIcon::Root:
            DrawDiffusedLine(draw_list, ImVec2(center.x - 4.0f, center.y + 7.5f),
                             ImVec2(center.x + 4.5f, center.y - 7.5f), col, 2.2f, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 7.0f, center.y + 7.5f),
                             ImVec2(center.x + 7.0f, center.y + 7.5f), col, 1.3f, is_bright, theme);
            break;
        case NavButtonIcon::Up:
            DrawDiffusedLine(draw_list, ImVec2(center.x, center.y + 7.0f),
                             ImVec2(center.x, center.y - 5.5f), col, t, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 5.5f, center.y - 0.5f),
                             ImVec2(center.x, center.y - 6.5f), col, t, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x + 5.5f, center.y - 0.5f),
                             ImVec2(center.x, center.y - 6.5f), col, t, is_bright, theme);
            break;
        case NavButtonIcon::Prev:
            DrawDiffusedLine(draw_list, ImVec2(center.x + 3.5f, center.y - 6.5f),
                             ImVec2(center.x - 3.5f, center.y), col, t, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 3.5f, center.y),
                             ImVec2(center.x + 3.5f, center.y + 6.5f), col, t, is_bright, theme);
            break;
        case NavButtonIcon::Next:
            DrawDiffusedLine(draw_list, ImVec2(center.x - 3.5f, center.y - 6.5f),
                             ImVec2(center.x + 3.5f, center.y), col, t, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x + 3.5f, center.y),
                             ImVec2(center.x - 3.5f, center.y + 6.5f), col, t, is_bright, theme);
            break;
        case NavButtonIcon::Refresh: {
            constexpr float kR = 6.8f;
            constexpr float kStart = 0.35f;
            constexpr float kEnd = 5.15f;
            draw_list->PathClear();
            draw_list->PathArcTo(center, kR, kStart, kEnd, 18);
            draw_list->PathStroke(col, ImDrawFlags_None, 1.8f);
            const ImVec2 tip(center.x + std::cos(kEnd) * kR, center.y + std::sin(kEnd) * kR);
            DrawDiffusedTriangle(draw_list,
                                 ImVec2(tip.x + 3.5f, tip.y + 1.0f),
                                 ImVec2(tip.x - 2.5f, tip.y - 3.5f),
                                 ImVec2(tip.x - 2.0f, tip.y + 3.5f),
                                 col, is_bright, theme);
            break;
        }
        case NavButtonIcon::ViewList:
            for (int row = -1; row <= 1; ++row) {
                const float y = center.y + static_cast<float>(row) * 5.0f;
                draw_list->AddRectFilled(ImVec2(center.x - 8.0f, y - 1.2f),
                                         ImVec2(center.x - 5.5f, y + 1.2f), col);
                DrawDiffusedLine(draw_list, ImVec2(center.x - 3.0f, y),
                                 ImVec2(center.x + 8.0f, y), col, 1.6f, is_bright, theme);
            }
            break;
        case NavButtonIcon::ViewIcons: {
            const float s = 5.2f;
            const float g = 2.0f;
            for (int r = 0; r < 2; ++r) {
                for (int c = 0; c < 2; ++c) {
                    const float x0 = center.x - s - g * 0.5f + static_cast<float>(c) * (s + g);
                    const float y0 = center.y - s - g * 0.5f + static_cast<float>(r) * (s + g);
                    DrawDiffusedRectOutline(draw_list, ImVec2(x0, y0), ImVec2(x0 + s, y0 + s),
                                            1.0f, col, 1.4f, is_bright, theme);
                }
            }
            break;
        }
        case NavButtonIcon::CdDisc:
            draw_list->AddCircle(center, 9.0f, col, 28, 1.8f);
            draw_list->AddCircle(center, 3.0f, col, 16, 1.5f);
            break;
        case NavButtonIcon::Folder:
            DrawDiffusedRectOutline(draw_list, ImVec2(center.x - 8.5f, center.y - 4.0f),
                                    ImVec2(center.x + 8.5f, center.y + 7.0f), 1.5f, col, 1.6f, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 8.5f, center.y - 4.0f),
                             ImVec2(center.x - 8.5f, center.y - 7.5f), col, 1.6f, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 8.5f, center.y - 7.5f),
                             ImVec2(center.x - 1.5f, center.y - 7.5f), col, 1.6f, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 1.5f, center.y - 7.5f),
                             ImVec2(center.x + 1.0f, center.y - 4.0f), col, 1.6f, is_bright, theme);
            break;
        case NavButtonIcon::Library:
            for (int i = -1; i <= 1; ++i) {
                const float x = center.x + static_cast<float>(i) * 5.5f;
                DrawDiffusedRectOutline(draw_list, ImVec2(x - 1.8f, center.y - 7.5f),
                                        ImVec2(x + 1.8f, center.y + 7.5f), 0.8f, col, 1.4f, is_bright, theme);
            }
            break;
        case NavButtonIcon::DiscInfo:
            draw_list->AddCircle(center, 9.0f, col, 28, 1.6f);
            draw_list->AddCircleFilled(ImVec2(center.x, center.y - 4.0f), 1.3f, col, 10);
            DrawDiffusedLine(draw_list, ImVec2(center.x, center.y - 1.0f),
                             ImVec2(center.x, center.y + 5.5f), col, 1.8f, is_bright, theme);
            break;
        case NavButtonIcon::Settings: {
            const float knob_x[3] = {-3.5f, 4.0f, -1.5f};
            for (int r = 0; r < 3; ++r) {
                const float y = center.y + static_cast<float>(r - 1) * 5.5f;
                DrawDiffusedLine(draw_list, ImVec2(center.x - 8.5f, y),
                                 ImVec2(center.x + 8.5f, y), col, 1.4f, is_bright, theme);
                draw_list->AddRectFilled(ImVec2(center.x + knob_x[r] - 2.0f, y - 2.5f),
                                         ImVec2(center.x + knob_x[r] + 2.0f, y + 2.5f), col, 1.0f);
            }
            break;
        }
        case NavButtonIcon::About:
            DrawDiffusedRectOutline(draw_list, ImVec2(center.x - 8.0f, center.y - 7.0f),
                                    ImVec2(center.x + 8.0f, center.y + 7.0f), 2.0f, col, 1.5f, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 4.5f, center.y - 2.0f),
                             ImVec2(center.x + 4.5f, center.y - 2.0f), col, 1.5f, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 4.5f, center.y + 2.5f),
                             ImVec2(center.x + 2.5f, center.y + 2.5f), col, 1.5f, is_bright, theme);
            break;
        case NavButtonIcon::Back:
            DrawDiffusedLine(draw_list, ImVec2(center.x + 7.5f, center.y),
                             ImVec2(center.x - 5.5f, center.y), col, t, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 1.0f, center.y - 5.5f),
                             ImVec2(center.x - 7.0f, center.y), col, t, is_bright, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 1.0f, center.y + 5.5f),
                             ImVec2(center.x - 7.0f, center.y), col, t, is_bright, theme);
            break;
    }
}

bool RenderHardwareNavButton(const char* str_id, const ImVec2& pos, const ImVec2& size,
                             NavButtonIcon icon, const char* label, const char* tooltip,
                             const UiTheme& theme, bool is_active, bool enabled) {
    ImDrawList* draw_list = ImGui::GetWindowDrawList();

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

    const bool has_label = (label != nullptr && label[0] != '\0');
    if (is_active) {
        const ImVec2 bar_min(b_min.x + (has_label ? 6.0f : 4.0f),
                             b_min.y + (has_label ? 8.0f : 7.0f));
        const ImVec2 bar_max(b_min.x + (has_label ? 10.0f : 7.5f),
                             b_max.y - (has_label ? 8.0f : 7.0f));
        DrawDiffusedRect(draw_list, bar_min, bar_max, has_label ? 1.5f : 1.2f,
                         theme.controls.icon_accent.active, true, theme);
    }

    const ImU32 col = theme.controls.button_label.resolve(state);
    const bool is_bright = state.enabled && (state.active || state.hovered || state.pressed);
    const float mid_y = (b_min.y + b_max.y) * 0.5f;

    if (has_label) {
        const ImVec2 icon_center(b_min.x + 28.0f, mid_y);
        DrawNavButtonIcon(draw_list, icon_center, icon, col, is_bright, theme);

        constexpr float kBtnFontSize = 18.0f;
        ImFont* font = ImGui::GetFont();
        const ImVec2 text_size = font->CalcTextSizeA(kBtnFontSize, 10000.0f, 0.0f, label);
        const ImVec2 text_pos(b_min.x + 48.0f, mid_y - text_size.y * 0.5f);
        DrawHardwareButtonLabel(draw_list, label, text_pos, col, state.active, is_bright, theme, kBtnFontSize);
    } else {
        const ImVec2 center((b_min.x + b_max.x) * 0.5f, mid_y);
        DrawNavButtonIcon(draw_list, center, icon, col, is_bright, theme);
    }

    if (tooltip && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tooltip);
    }
    return state.enabled && ImGui::IsItemClicked(ImGuiMouseButton_Left);
}

bool RenderHardwareIconButton(const char* str_id, const ImVec2& pos, const ImVec2& size,
                              NavButtonIcon icon, const char* tooltip,
                              const UiTheme& theme, bool is_active, bool enabled) {
    return RenderHardwareNavButton(str_id, pos, size, icon, nullptr, tooltip, theme, is_active, enabled);
}

void DrawBoldSettingLabel(const char* label) {
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
    draw_list->AddText(pos, col, label);
    draw_list->AddText(ImVec2(pos.x + 0.8f, pos.y), col, label);
    const ImVec2 sz = ImGui::CalcTextSize(label);
    ImGui::Dummy(ImVec2(sz.x + 1.0f, sz.y));
}

} // namespace mycds::gui
