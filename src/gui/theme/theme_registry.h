#pragma once

#include <string_view>
#include <vector>

#include "gui/theme/ui_theme.h"

namespace mycds::gui {

/// Builds the default Dark (Brushed Charcoal) semantic theme preset.
[[nodiscard]] UiTheme MakeDarkTheme();

/// Builds the default Light (Stainless Steel) semantic theme preset.
[[nodiscard]] UiTheme MakeLightTheme();

/// Builds the vintage Champagne & Amber showcase theme preset.
[[nodiscard]] UiTheme MakeChampagneAmberTheme();

/// Builds the classic Phosphor Green showcase theme preset.
[[nodiscard]] UiTheme MakePhosphorGreenTheme();

/// Applies a theme's ImGui style colors to the current ImGui context (no-op if no context exists).
void ApplyImGuiThemeColors(const UiTheme& theme);

/// Registry managing built-in and registered UI themes.
class ThemeRegistry {
public:
    ThemeRegistry();

    void register_theme(UiTheme theme);

    [[nodiscard]] const UiTheme* find_theme(std::string_view id) const noexcept;
    [[nodiscard]] const UiTheme& get_theme_or_default(std::string_view id) const noexcept;
    [[nodiscard]] const std::vector<UiTheme>& themes() const noexcept;

private:
    std::vector<UiTheme> themes_{};
};

/// Accesses the process-wide default theme registry (initialized with built-in presets).
[[nodiscard]] ThemeRegistry& GetThemeRegistry();

} // namespace mycds::gui
