#include "gui/state/gui_session_state.h"

#include <algorithm>
#include <utility>

namespace mycds::gui {

GuiSessionState::GuiSessionState()
    : model() {}

GuiSessionState::GuiSessionState(mycds::PlaybackControllerConfig controller_config)
    : model(std::move(controller_config)) {}

void GuiSessionState::load_persistent_state() {
    persistent = load_ui_state(default_ui_state_path());
}

void GuiSessionState::save_persistent_state() const {
    save_ui_state(default_ui_state_path(), persistent);
}

void GuiSessionState::persist_playback_position() {
    PersistentUiState st = load_ui_state(default_ui_state_path());
    if (model.has_real_source()) {
        st.last_source_path = model.source_path();
        st.last_source_is_device = model.source_is_device();
        st.last_track = std::max(1, model.current_track_number());
        st.last_position_seconds = std::max(0.0, model.track_elapsed_seconds());
    } else if (!model.has_disc()) {
        st.last_source_path.clear();
        st.last_source_is_device = false;
        st.last_track = 1;
        st.last_position_seconds = 0.0;
    }
    save_ui_state(default_ui_state_path(), st);
    persistent = st;
}

} // namespace mycds::gui
