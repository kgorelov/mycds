#pragma once

#include "gui/state/gui_session_state.h"
#include "imgui.h"

namespace mycds::gui {

/// Processes global and main-player keyboard shortcuts for the current ImGui frame.
void HandlePlayerShortcuts(GuiSessionState& session, ImGuiIO& io, bool& running);

} // namespace mycds::gui
