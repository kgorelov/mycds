#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "gui/theme/theme_registry.h"
#include "gui/theme/ui_theme.h"

namespace mycds::gui {

/// Parses a `#RRGGBB` or `#RRGGBBAA` hex color string into `ImU32`.
[[nodiscard]] std::optional<ImU32> parse_hex_color_u32(std::string_view hex) noexcept;

/// Parses a `#RRGGBB` or `#RRGGBBAA` hex color string into `ImVec4` (0..1 components).
[[nodiscard]] std::optional<ImVec4> parse_hex_color_vec4(std::string_view hex) noexcept;

/// Loads a UiTheme from a JSON string, inheriting unset tokens from the `"base"` theme
/// (defaults to `"dark"` when omitted). Looks up base themes in `base_registry` if provided,
/// or built-in presets otherwise.
[[nodiscard]] std::optional<UiTheme> load_theme_from_json_string(
    std::string_view json_text,
    const ThemeRegistry* base_registry = nullptr,
    std::string* error_out = nullptr);

/// Loads a UiTheme from a JSON file path.
[[nodiscard]] std::optional<UiTheme> load_theme_from_file(
    const std::filesystem::path& path,
    const ThemeRegistry* base_registry = nullptr,
    std::string* error_out = nullptr);

/// Returns `$XDG_CONFIG_HOME/mycds/themes` or `~/.config/mycds/themes`.
[[nodiscard]] std::filesystem::path default_themes_dir();

/// Discovers and registers all valid `*.json` themes from `themes_dir` into `registry`.
/// Malformed files are skipped and optionally recorded in `warnings`.
/// Returns the number of themes successfully loaded and registered.
std::size_t load_user_themes_into_registry(
    ThemeRegistry& registry,
    const std::filesystem::path& themes_dir,
    std::vector<std::string>* warnings = nullptr);

} // namespace mycds::gui
