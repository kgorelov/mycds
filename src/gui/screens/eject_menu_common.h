#pragma once

#include <cstdint>
#include <string>

#include "gui/theme/ui_theme.h"
#include "imgui.h"

namespace mycds::gui {

struct ScopedSearchBarStyle {
    explicit ScopedSearchBarStyle(const UiTheme& theme);
    ~ScopedSearchBarStyle();

    ScopedSearchBarStyle(const ScopedSearchBarStyle&) = delete;
    ScopedSearchBarStyle& operator=(const ScopedSearchBarStyle&) = delete;
};

enum class NavButtonIcon {
    Home,
    Root,
    Up,
    Prev,
    Next,
    Refresh,
    ViewList,
    ViewIcons,
    CdDisc,
    Folder,
    Library,
    DiscInfo,
    Settings,
    About,
    Back
};

void DrawCornerScrews(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos,
                      const UiTheme& theme);

[[nodiscard]] std::string FormatDurationMmSs(int total_seconds);
[[nodiscard]] std::string FormatFileSize(std::uintmax_t bytes);
[[nodiscard]] std::string EllipsizeText(ImFont* font, float font_size,
                                        const std::string& text, float max_width);

void DrawCenteredText(ImDrawList* draw_list, ImFont* font, float font_size,
                      float box_x, float box_w, float y, ImU32 col, const std::string& text);

void DrawHighlightedText(ImDrawList* draw_list,
                         ImVec2& pos,
                         const std::string& text,
                         const std::string& query_lower,
                         ImU32 normal_col,
                         ImU32 highlight_col);

void DrawNavButtonIcon(ImDrawList* draw_list, const ImVec2& center, NavButtonIcon icon,
                       ImU32 col, bool is_bright, const UiTheme& theme);

bool RenderHardwareNavButton(const char* str_id, const ImVec2& pos, const ImVec2& size,
                             NavButtonIcon icon, const char* label, const char* tooltip,
                             const UiTheme& theme, bool is_active = false, bool enabled = true);

bool RenderHardwareIconButton(const char* str_id, const ImVec2& pos, const ImVec2& size,
                              NavButtonIcon icon, const char* tooltip,
                              const UiTheme& theme, bool is_active = false, bool enabled = true);

void DrawBoldSettingLabel(const char* label);

} // namespace mycds::gui
