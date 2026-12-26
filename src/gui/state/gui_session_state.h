#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "gui/artwork_texture_cache.h"
#include "gui/cd_display_model.h"
#include "gui/eject_menu_state.h"
#include "library/library.hpp"
#include "library/library_manager.hpp"
#include "library/library_metadata_cache.hpp"
#include "source/physical_cd_source.hpp"

namespace mycds::library {
struct EnrichmentResult;
}

namespace mycds::gui {

/// Tracks short-click vs. long-press seeking for transport Prev/Next buttons.
struct SeekHoldTracker {
    double press_start_time{0.0};
    bool is_held{false};
    bool did_long_press{false};

    template <typename ShortClickFn, typename HoldSeekFn>
    void update(bool button_active, double now, double dt, bool shift_down,
                ShortClickFn&& on_short_click, HoldSeekFn&& on_hold_seek) {
        if (button_active) {
            if (!is_held) {
                is_held = true;
                press_start_time = now;
                did_long_press = false;
            } else if ((now - press_start_time) > 0.38) {
                did_long_press = true;
                const double speed = shift_down ? 60.0 : 20.0;
                on_hold_seek(speed * dt);
            }
        } else if (is_held) {
            if (!did_long_press) {
                on_short_click();
            }
            is_held = false;
            did_long_press = false;
        }
    }
};

struct CdDriveScreenState {
    bool initialized{false};
    std::vector<mycds::CdDriveInfo> drives{};
    int selected_index{0};
    std::string status_message{};
    bool status_is_error{false};
};

struct ImageBrowserViewState {
    bool initialized{false};
    FileBrowserState browser{};
    char path_buf[512]{};
    std::filesystem::path synced_dir{};
    std::size_t current_dir_audio_count{0};
    bool parent_selected{false};
    std::string import_status{};
    bool import_status_is_error{false};
};

struct LibraryScreenViewState {
    mycds::library::LibraryManager manager{};
    std::string selected_library_id{}; // "__all__" for aggregated view
    std::vector<mycds::library::PlaylistSummary> playlists{};
    LibraryCatalogState catalog{};
    ArtworkTextureCache artwork_textures{};
    std::string active_disc_uid{};
    char search_buf[128]{};

    [[nodiscard]] std::shared_ptr<mycds::library::ILibrary> resolve_library(
        std::string_view library_id) const;
    [[nodiscard]] CachedTextureInfo load_entry_artwork(
        const LibraryEntry& entry,
        mycds::library::ArtworkRole role,
        std::uint32_t index,
        mycds::library::ArtworkVariant variant);
};

struct DiskInfoViewState {
    DiskInfoState info{};
    int narrow_tab{0}; // 0 = Cover, 1 = Album Info, 2 = Tracks Info
    std::size_t enriched_inlay_index{0};
};

struct LibraryDialogState {
    bool open{false};
    bool request_open_popup{false};
    bool is_edit_mode{false};
    bool request_open_confirm_create{false};
    std::string editing_library_id{};
    std::string original_path{};
    int library_type_idx{0}; // 0 = Local Filesystem, 1 = Mock Library
    char name_buf[128]{};
    char path_buf[512]{};
    bool enabled{true};
    bool import_enabled{false};
    bool icon_view{false};
    bool parent_selected{false};
    bool focus_browser{false};
    std::optional<std::size_t> selected_dir_idx{};
    FileBrowserState browser{};
    std::filesystem::path synced_dir{};
    std::string error_message{};
};

struct SettingsViewState {
    int active_tab{0};
    std::string status_message{};
    std::string selected_library_id{};
    LibraryDialogState library_dialog{};
};

/// Engine-agnostic presentation state shared across all widgets, screens, and UI engines.
/// Eliminates hidden function-local static variables so UI state is explicit and testable.
struct GuiSessionState {
    CdDisplayModel model;
    PersistentUiState persistent{};

    // Player view transient interaction state
    SeekHoldTracker prev_seek{};
    SeekHoldTracker next_seek{};
    int playlist_dblclick_suppress_track{-1};
    double volume_key_hold_seconds{0.0};

    // Eject menu per-screen state
    EjectMenuScreen previous_eject_screen{EjectMenuScreen::Cd};
    CdDriveScreenState cd_screen{};
    ImageBrowserViewState image_screen{};
    LibraryScreenViewState library_screen{};
    DiskInfoViewState disk_info_screen{};
    SettingsViewState settings_screen{};

    struct RecordImportJob;
    struct EnrichmentJob;
    std::unique_ptr<RecordImportJob> record_job_{};
    std::unique_ptr<EnrichmentJob> enrichment_job_{};
    std::string last_enrichment_toc_sig_{};
    std::string cached_enrichment_toc_sig_{};
    std::shared_ptr<const mycds::library::EnrichmentResult> cached_enrichment_{};
    mutable std::string record_check_key_{};
    mutable bool record_check_cached_result_{false};
    mutable std::string record_check_cached_reason_{};

    GuiSessionState();
    explicit GuiSessionState(mycds::PlaybackControllerConfig controller_config);
    ~GuiSessionState();
    GuiSessionState(const GuiSessionState&) = delete;
    GuiSessionState& operator=(const GuiSessionState&) = delete;

    [[nodiscard]] bool is_record_import_active() const noexcept;
    [[nodiscard]] bool is_enrichment_active() const noexcept;
    [[nodiscard]] bool can_record_current_disc(std::string* out_reason = nullptr) const;
    bool start_record_import(const std::filesystem::path& descriptor_path, bool close_eject_menu);
    void cancel_record_import();
    void poll_record_import();
    void poll_background_enrichment();
    void cancel_background_enrichment();
    void invalidate_record_check_cache() noexcept;

    void load_persistent_state();
    void save_persistent_state() const;
    void persist_playback_position();
    void select_managed_library(std::string_view library_id);
    void load_configured_libraries_from_settings(const AppSettings& settings);
    void sync_configured_libraries_to_settings(AppSettings& settings) const;
};

} // namespace mycds::gui
