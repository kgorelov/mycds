#pragma once

#include "cd_display_model.h"
#include "gui/theme/ui_theme.h"
#include "imgui.h"

namespace mycds::gui {

class CdBrushedMetal;

void SetActiveTheme(AppTheme theme);
[[nodiscard]] AppTheme GetActiveTheme();
void SetActiveUiTheme(const UiTheme* theme);
[[nodiscard]] const UiTheme& GetActiveUiTheme();
void SetActiveBrushedMetal(const CdBrushedMetal* metal);
[[nodiscard]] const CdBrushedMetal* GetActiveBrushedMetal();

/// Draws a panel chassis frame using the currently bound brushed-metal renderer (if any).
void DrawActivePanelChassis(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos,
                            const UiTheme& theme, float rounding = 8.0f);

/// Draws a recessed socket frame behind a hardware button.
void DrawHardwareButtonSocket(ImDrawList* draw_list, const ImVec2& socket_min, const ImVec2& socket_max,
                              const UiTheme& theme);

/// Draws a brushed-titanium hardware button face with 3D machined bevels.
void DrawButtonBrushedFace(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos,
                           const WidgetState& state, const UiTheme& theme);

/// Draws a small chassis screw/bolt matching the CD player panel corners.
void DrawChassisScrew(ImDrawList* draw_list, const ImVec2& pos, const UiTheme& theme);

/// Softly diffused backlit triangle primitive.
void DrawDiffusedTriangle(ImDrawList* draw_list, const ImVec2& p1, const ImVec2& p2, const ImVec2& p3,
                          ImU32 core_col, bool is_bright, const UiTheme& theme);

/// Softly diffused backlit rectangle primitive (filled).
void DrawDiffusedRect(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos, float rounding,
                      ImU32 core_col, bool is_bright, const UiTheme& theme);

/// Softly diffused backlit hollow rectangle outline primitive.
void DrawDiffusedRectOutline(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos, float rounding,
                             ImU32 core_col, float core_thickness, bool is_bright, const UiTheme& theme);

/// Softly diffused backlit line primitive.
void DrawDiffusedLine(ImDrawList* draw_list, const ImVec2& p1, const ImVec2& p2,
                      ImU32 core_col, float core_thickness, bool is_bright, const UiTheme& theme);

/// Draws a backlit hardware button text label with recessed drop shadow,
/// optional glow bloom, and bold double-pass stroke at the given position.
void DrawHardwareButtonLabel(ImDrawList* draw_list, const char* label, const ImVec2& text_pos,
                             ImU32 text_col, bool is_active, bool is_bright,
                             const UiTheme& theme, float font_size = 18.0f);

/// Renders a tactile brushed-metal hardware button with a centered backlit label
/// and an optional active LED bar on the left edge. Returns true when clicked.
bool RenderHardwareTextButton(const char* str_id, const char* label,
                              const ImVec2& pos, const ImVec2& size,
                              const UiTheme& theme,
                              bool is_active = false, bool enabled = true);

} // namespace mycds::gui
