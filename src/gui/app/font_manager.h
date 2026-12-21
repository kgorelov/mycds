#pragma once

#include <array>

#include "gui/cd_display_model.h"
#include "imgui.h"

namespace mycds::gui {

/// Loads embedded fonts with UTF-8/Cyrillic fallback and applies active font & scale.
class FontManager {
public:
    void load_embedded_fonts(ImGuiIO& io);
    void apply_font(ImGuiIO& io, AppFont font) const;
    void apply_font_size(AppFontSize font_size) const;

private:
    std::array<ImFont*, 6> fonts_{};
};

} // namespace mycds::gui
