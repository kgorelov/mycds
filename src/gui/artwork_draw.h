#pragma once

#include "gui/theme/ui_theme.h"
#include "imgui.h"

namespace mycds::gui {

/// Draws a stylized optical CD disc centered at `center` with outer radius `radius`.
/// Uses `state.enabled` to distinguish present/active discs from empty silhouettes.
void DrawStylizedOpticalDisc(ImDrawList* draw_list, const ImVec2& center, float radius,
                             const UiTheme& theme, const WidgetState& state,
                             bool show_sheen = true);

/// Draws a 1:1 CD jewel-case placeholder frame with spine and optical disc inside.
void DrawJewelCasePlaceholder(ImDrawList* draw_list, const ImVec2& case_min, const ImVec2& case_max,
                              const UiTheme& theme, const WidgetState& state);

/// Draws a physical optical CD-ROM drive icon with disc entering the front bezel tray.
void DrawCdRomDriveIcon(ImDrawList* draw_list, const ImVec2& center,
                        bool has_disc, const UiTheme& theme, const WidgetState& state);

/// Draws a file browser icon (parent dir, folder, disc image, or generic document).
void DrawBrowserEntryIcon(ImDrawList* draw_list, const ImVec2& center,
                          bool is_parent, bool is_dir, bool is_image,
                          const UiTheme& theme, const WidgetState& state);

} // namespace mycds::gui
