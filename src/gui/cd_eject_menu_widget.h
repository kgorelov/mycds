#pragma once

#include "gui/state/gui_session_state.h"
#include "gui/theme/ui_theme.h"
#include "imgui.h"

namespace mycds::gui {

/// Renders the full-window Eject Menu screen with a left navigation panel
/// (CD, Image/File, Library, Disc Info, Settings, About, and bottom-anchored Back)
/// and a right-hand content panel for the active screen.
void RenderEjectMenu(GuiSessionState& session, const UiTheme& theme,
                     const ImVec2& size = ImVec2(0.0f, 0.0f));

} // namespace mycds::gui
