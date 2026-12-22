#include "gui/state/gui_session_state.h"

#include "library/mock_library.hpp"

#include <algorithm>
#include <utility>

namespace mycds::gui {

GuiSessionState::GuiSessionState()
    : model() {
    set_active_library(mycds::library::create_default_mock_library(), nullptr);
}

GuiSessionState::GuiSessionState(mycds::PlaybackControllerConfig controller_config)
    : model(std::move(controller_config)) {
    set_active_library(mycds::library::create_default_mock_library(), nullptr);
}

void GuiSessionState::set_active_library(
    std::shared_ptr<mycds::library::ILibrary> library,
    mycds::library::LibraryMetadataCache* cache) {
    library_screen.active_library = std::move(library);
    sync_active_library(cache);
}

void GuiSessionState::sync_active_library(mycds::library::LibraryMetadataCache* cache) {
    if (!library_screen.active_library) {
        return;
    }
    library_screen.catalog.load_from_library(*library_screen.active_library, cache);
    const LibraryEntry* active = library_screen.active_disc_uid.empty()
        ? library_screen.catalog.find_by_album(model.artist_name(), model.album_title())
        : library_screen.catalog.find_by_disc_uid(library_screen.active_disc_uid);
    disk_info_screen.info.sync_from_entry(active);
}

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
