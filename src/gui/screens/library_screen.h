#pragma once

#include "gui/state/gui_session_state.h"
#include "gui/theme/ui_theme.h"

namespace mycds::gui {

void RenderLibraryScreen(GuiSessionState& session, bool just_entered, const UiTheme& theme);

} // namespace mycds::gui
