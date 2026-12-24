#include "gui/state/gui_session_state.h"

#include "library/mock_library.hpp"

#include <algorithm>
#include <utility>

namespace mycds::gui {

GuiSessionState::GuiSessionState()
    : model() {
    auto mock_lib = mycds::library::create_default_mock_library();
    library_screen.manager.registerLibraryInstance(mock_lib, true);
    set_active_library(std::move(mock_lib), nullptr);
}

GuiSessionState::GuiSessionState(mycds::PlaybackControllerConfig controller_config)
    : model(std::move(controller_config)) {
    auto mock_lib = mycds::library::create_default_mock_library();
    library_screen.manager.registerLibraryInstance(mock_lib, true);
    set_active_library(std::move(mock_lib), nullptr);
}

void GuiSessionState::set_active_library(
    std::shared_ptr<mycds::library::ILibrary> library,
    std::shared_ptr<mycds::library::LibraryMetadataCache> cache) {
    library_screen.active_library = std::move(library);
    library_screen.active_cache = std::move(cache);
    if (library_screen.active_library) {
        library_screen.selected_library_id =
            library_screen.active_library->getLibraryInfo().libraryId;
    } else {
        library_screen.selected_library_id.clear();
    }
    sync_active_library(library_screen.active_cache.get());
}

void GuiSessionState::select_managed_library(std::string_view library_id) {
    library_screen.manager.refreshOnlineStatus();
    if (library_id.empty()) {
        library_screen.selected_library_id.clear();
        library_screen.active_library.reset();
        library_screen.active_cache.reset();
        library_screen.catalog.load_from_snapshot(mycds::library::LibraryCacheSnapshot{});
        library_screen.playlists.clear();
        disk_info_screen.info.sync_from_entry(nullptr);
        return;
    }
    if (library_id == "__all__") {
        library_screen.selected_library_id = "__all__";
        library_screen.active_library.reset();
        library_screen.active_cache.reset();
        const auto agg = library_screen.manager.buildAggregatedSnapshot();
        library_screen.catalog.load_from_snapshot(agg);
        library_screen.playlists = agg.playlists;
        const LibraryEntry* active = library_screen.active_disc_uid.empty()
            ? library_screen.catalog.find_by_album(model.artist_name(), model.album_title())
            : library_screen.catalog.find_by_disc_uid(library_screen.active_disc_uid);
        disk_info_screen.info.sync_from_entry(active);
        return;
    }

    auto* managed = library_screen.manager.findById(library_id);
    if (!managed) {
        return;
    }
    library_screen.selected_library_id = managed->config.libraryId;
    library_screen.active_library = managed->library;
    library_screen.active_cache = managed->cache;
    try {
        const auto sync_res = library_screen.manager.syncLibrary(managed->config.libraryId);
        library_screen.catalog.load_from_snapshot(sync_res.snapshot);
        library_screen.playlists = sync_res.snapshot.playlists;
    } catch (...) {
        library_screen.playlists.clear();
    }
    const LibraryEntry* active = library_screen.active_disc_uid.empty()
        ? library_screen.catalog.find_by_album(model.artist_name(), model.album_title())
        : library_screen.catalog.find_by_disc_uid(library_screen.active_disc_uid);
    disk_info_screen.info.sync_from_entry(active);
}

void GuiSessionState::load_configured_libraries_from_settings(const AppSettings& settings) {
    if (settings.libraries.has_value()) {
        library_screen.manager.clear();
        for (const auto& cfg : *settings.libraries) {
            try {
                if (cfg.type == mycds::library::LibraryType::Mock) {
                    (void)library_screen.manager.addMockLibrary(
                        cfg.display_name, cfg.library_id, cfg.enabled, cfg.import_enabled);
                } else if (!cfg.path.empty()) {
                    (void)library_screen.manager.addOrOpenLocalLibrary(
                        cfg.path, cfg.display_name, false, cfg.library_id, cfg.enabled, cfg.import_enabled);
                }
            } catch (...) {
                // Keep startup resilient if a configured library cannot be opened.
            }
        }
    }
    if (!settings.active_library_id.empty()) {
        if (settings.active_library_id == "__all__") {
            select_managed_library("__all__");
            return;
        }
        if (const auto* m = library_screen.manager.findById(settings.active_library_id);
            m != nullptr && m->config.enabled) {
            select_managed_library(settings.active_library_id);
            return;
        }
    }

    const auto* current = library_screen.manager.findById(library_screen.selected_library_id);
    if (current != nullptr && current->config.enabled) {
        return;
    }
    for (const auto& m : library_screen.manager.libraries()) {
        if (m.config.enabled) {
            select_managed_library(m.config.libraryId);
            return;
        }
    }
    select_managed_library("");
}

void GuiSessionState::sync_configured_libraries_to_settings(AppSettings& settings) const {
    std::vector<ConfiguredLibrary> list;
    const auto configs = library_screen.manager.exportConfigs();
    list.reserve(configs.size());
    for (const auto& cfg : configs) {
        list.push_back(ConfiguredLibrary{
            .library_id = cfg.libraryId,
            .type = cfg.type,
            .path = cfg.path,
            .display_name = cfg.displayName,
            .enabled = cfg.enabled,
            .import_enabled = cfg.importEnabled,
        });
    }
    settings.libraries = std::move(list);
    settings.active_library_id = library_screen.selected_library_id;
}

void GuiSessionState::sync_active_library(mycds::library::LibraryMetadataCache* cache) {
    if (!library_screen.active_library) {
        return;
    }
    mycds::library::LibraryMetadataCache* effective_cache =
        cache != nullptr ? cache : library_screen.active_cache.get();
    if (effective_cache != nullptr) {
        const auto res = effective_cache->syncFromLibrary(*library_screen.active_library);
        library_screen.catalog.load_from_snapshot(res.snapshot);
        library_screen.playlists = res.snapshot.playlists;
    } else {
        library_screen.catalog.load_from_library(*library_screen.active_library, nullptr);
        try {
            library_screen.playlists = library_screen.active_library->listPlaylists();
        } catch (...) {
            library_screen.playlists.clear();
        }
    }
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
