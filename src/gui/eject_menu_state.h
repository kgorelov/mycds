#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "cd_display_model.h"
#include "library/library.hpp"
#include "library/library_metadata_cache.hpp"
#include "library/library_types.hpp"

namespace mycds::gui {

struct FileBrowserEntry {
    std::string name{};
    std::filesystem::path path{};
    bool isDirectory{false};
    std::uintmax_t fileSize{0};
};

/// Pure C++ filesystem browser state for selecting .cue and .toc disc images.
class FileBrowserState {
public:
    FileBrowserState();
    explicit FileBrowserState(const std::filesystem::path& initial_dir);

    bool navigate_to(const std::filesystem::path& dir);
    bool navigate_up();
    void refresh();

    void select_entry(std::size_t index);
    void move_selection(int delta);
    /// Activates an entry (enters directory, or selects file and returns true if ready to load).
    bool activate_entry(std::size_t index);

    void set_show_all_files(bool show_all);
    [[nodiscard]] bool show_all_files() const;

    void set_filter_query(const std::string& query);
    void clear_filter_query();
    [[nodiscard]] const std::string& filter_query() const;

    [[nodiscard]] const std::filesystem::path& current_dir() const;
    [[nodiscard]] const std::vector<FileBrowserEntry>& entries() const;
    [[nodiscard]] std::optional<std::size_t> selected_index() const;
    [[nodiscard]] const std::filesystem::path& selected_file() const;
    [[nodiscard]] const std::string& error_message() const;
    void set_error_message(const std::string& msg);
    void clear_error_message();

    static bool is_supported_image_extension(const std::filesystem::path& p);

private:
    void rebuild_filtered_entries();

    std::filesystem::path current_dir_{};
    std::vector<FileBrowserEntry> all_entries_{};
    std::vector<FileBrowserEntry> entries_{};
    std::optional<std::size_t> selected_index_{};
    std::filesystem::path selected_file_{};
    bool show_all_files_{false};
    std::string filter_query_{};
    std::string error_message_{};
};

// -----------------------------------------------------------------------------
// Library Catalog State (backed by ILibrary / LibraryMetadataCache)
// -----------------------------------------------------------------------------

struct InlayImageSlot {
    std::string label{};
    std::string subtitle{};
    mycds::library::ArtworkRole role{mycds::library::ArtworkRole::FrontCover};
    std::uint32_t index{0};
};

struct EditorialSource {
    std::string sourceName{};
    std::string text{};
};

struct LibraryEntry {
    std::string discUid{};
    std::string libraryId{};
    mycds::library::DiscKind kind{mycds::library::DiscKind::MetadataOnly};
    std::string artist{};
    std::string album{};
    int year{0};
    std::optional<int> releaseYear{};
    std::string genre{};
    std::string addedDate{}; // ISO YYYY-MM-DD
    bool hasFrontCover{false};
    std::vector<TrackInfo> tracks{};
    std::vector<InlayImageSlot> inlaySlots{};
    std::vector<EditorialSource> editorialSources{};
};

[[nodiscard]] LibraryEntry library_entry_from_disc_record(
    const mycds::library::DiscRecord& record,
    std::string_view library_id = {});

enum class LibrarySortMode {
    Relevance,
    YearNewest,
    YearOldest,
    RecentlyAdded
};

/// Search, filter, and sort state for the CD Library screen, backed by ILibrary snapshots.
class LibraryCatalogState {
public:
    LibraryCatalogState();
    explicit LibraryCatalogState(std::vector<LibraryEntry> entries);

    /// Populates catalog entries from an ILibrary (optionally using LibraryMetadataCache
    /// for incremental revision sync).
    void load_from_library(
        const mycds::library::ILibrary& library,
        mycds::library::LibraryMetadataCache* cache = nullptr);

    /// Populates catalog entries from a previously loaded cache snapshot.
    void load_from_snapshot(const mycds::library::LibraryCacheSnapshot& snapshot);

    /// Populates aggregated "All Libraries" entries while preserving each disc's owning libraryId.
    void load_from_snapshots(const std::vector<mycds::library::LibraryCacheSnapshot>& snapshots);

    [[nodiscard]] const std::vector<LibraryEntry>& entries() const noexcept;
    [[nodiscard]] const LibraryEntry* find_by_disc_uid(std::string_view disc_uid) const noexcept;
    [[nodiscard]] const LibraryEntry* find_by_album(std::string_view artist,
                                                    std::string_view album) const;

    void set_search_query(const std::string& query);
    [[nodiscard]] const std::string& search_query() const;

    void set_genre_filter(const std::string& genre);
    [[nodiscard]] const std::string& genre_filter() const;

    void set_sort_mode(LibrarySortMode mode);
    [[nodiscard]] LibrarySortMode sort_mode() const;

    [[nodiscard]] std::vector<std::string> available_genres() const;
    [[nodiscard]] std::vector<const LibraryEntry*> filtered_entries() const;

    void set_selected_index(std::size_t index);
    void clear_selection();
    [[nodiscard]] std::optional<std::size_t> selected_index() const;

    [[nodiscard]] const std::string& library_id() const noexcept;
    [[nodiscard]] const std::string& library_name() const noexcept;
    [[nodiscard]] bool library_online() const noexcept;
    [[nodiscard]] std::uint64_t catalog_revision() const noexcept;

private:
    std::vector<LibraryEntry> entries_{};
    std::string library_id_{};
    std::string library_name_{};
    bool library_online_{true};
    std::uint64_t catalog_revision_{0};
    std::string search_query_{};
    std::string genre_filter_{};
    LibrarySortMode sort_mode_{LibrarySortMode::Relevance};
    std::optional<std::size_t> selected_index_{};
};

// -----------------------------------------------------------------------------
// Disk Info & Inlay Gallery State
// -----------------------------------------------------------------------------

/// Holds cover/inlay slot selection and editorial source tabs for Disk Info.
class DiskInfoState {
public:
    DiskInfoState();

    /// Synchronizes inlay artwork slots, release year, and editorial articles
    /// from the currently active library entry (resetting inlay index only when
    /// switching to a different disc).
    void sync_from_entry(const LibraryEntry* entry);

    void next_inlay();
    void prev_inlay();
    [[nodiscard]] std::size_t active_inlay_index() const;
    [[nodiscard]] const std::vector<InlayImageSlot>& inlay_slots() const;

    void set_active_source_index(std::size_t index);
    [[nodiscard]] std::size_t active_source_index() const;

    [[nodiscard]] std::optional<int> release_year_for_album(const std::string& artist,
                                                              const std::string& album) const;
    [[nodiscard]] std::vector<EditorialSource> editorial_sources_for_album(const std::string& artist,
                                                                           const std::string& album) const;

private:
    std::vector<InlayImageSlot> inlay_slots_{};
    std::size_t active_inlay_index_{0};
    std::size_t active_source_index_{0};
    std::string synced_disc_uid_{};
    std::string synced_artist_{};
    std::string synced_album_{};
    std::optional<int> synced_release_year_{};
    std::vector<EditorialSource> synced_editorial_sources_{};
};

// -----------------------------------------------------------------------------
// Settings & UI State Persistence
// -----------------------------------------------------------------------------

struct PersistentUiState {
    EjectMenuScreen last_eject_screen{EjectMenuScreen::Cd};
    std::string last_visited_dir{};
    std::string last_cd_rom{};
    std::string last_source_path{};
    bool last_source_is_device{false};
    int last_track{1};
    double last_position_seconds{0.0};
};

/// Case-folds UTF-8 text (ASCII, Cyrillic, Latin-1/Extended-A, Greek) for case-insensitive matching.
[[nodiscard]] std::string to_lower_utf8(std::string_view text);

/// Parses a time string ("90", "45.5", "01:30", "01:30.5", "1:02:03") into seconds.
[[nodiscard]] std::optional<double> parse_seek_time_seconds(std::string_view text);

std::filesystem::path default_settings_path();
AppSettings load_app_settings(const std::filesystem::path& path);
bool save_app_settings(const std::filesystem::path& path, const AppSettings& settings);

std::filesystem::path default_ui_state_path();
PersistentUiState load_ui_state(const std::filesystem::path& path);
bool save_ui_state(const std::filesystem::path& path, const PersistentUiState& state);

} // namespace mycds::gui
