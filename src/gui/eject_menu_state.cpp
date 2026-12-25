#include "eject_menu_state.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

#include "gui/state/json_kv.h"
#include "library/library_json.hpp"
#include "library/mock_library.hpp"

namespace mycds::gui {

namespace {

std::uint32_t lowercase_codepoint(std::uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') {
        return cp + ('a' - 'A');
    }
    if ((cp >= 0x00C0 && cp <= 0x00D6) || (cp >= 0x00D8 && cp <= 0x00DE)) {
        return cp + 0x20;
    }
    if ((cp >= 0x0100 && cp <= 0x012E) ||
        (cp >= 0x0132 && cp <= 0x0136) ||
        (cp >= 0x014A && cp <= 0x0176)) {
        return (cp % 2 == 0) ? (cp + 1) : cp;
    }
    if ((cp >= 0x0139 && cp <= 0x0147) ||
        (cp >= 0x0179 && cp <= 0x017D)) {
        return (cp % 2 == 1) ? (cp + 1) : cp;
    }
    if (cp == 0x0178) {
        return 0x00FF;
    }
    if (cp >= 0x0391 && cp <= 0x03AB && cp != 0x03A2) {
        return cp + 0x20;
    }
    if (cp >= 0x0400 && cp <= 0x040F) {
        return cp + 0x50;
    }
    if (cp >= 0x0410 && cp <= 0x042F) {
        return cp + 0x20;
    }
    if ((cp >= 0x0460 && cp <= 0x0480) ||
        (cp >= 0x048A && cp <= 0x04BE) ||
        (cp >= 0x04D0 && cp <= 0x04FE)) {
        return (cp % 2 == 0) ? (cp + 1) : cp;
    }
    if (cp >= 0x04C1 && cp <= 0x04CD) {
        return (cp % 2 == 1) ? (cp + 1) : cp;
    }
    return cp;
}

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::string to_lower_ascii(std::string_view s) {
    return to_lower_utf8(s);
}

std::filesystem::path default_start_directory() {
    std::error_code ec;
    if (const char* home = std::getenv("HOME")) {
        std::filesystem::path home_path(home);
        if (std::filesystem::exists(home_path, ec) && std::filesystem::is_directory(home_path, ec)) {
            return home_path;
        }
    }
    auto cwd = std::filesystem::current_path(ec);
    if (!ec && !cwd.empty()) {
        return cwd;
    }
    return std::filesystem::path("/");
}

} // namespace

FileBrowserState::FileBrowserState()
    : FileBrowserState(default_start_directory()) {}

FileBrowserState::FileBrowserState(const std::filesystem::path& initial_dir) {
    if (!navigate_to(initial_dir)) {
        navigate_to(default_start_directory());
    }
}

bool FileBrowserState::is_supported_image_extension(const std::filesystem::path& p) {
    const std::string ext = to_lower_ascii(p.extension().string());
    return ext == ".cue" || ext == ".toc";
}

bool FileBrowserState::navigate_to(const std::filesystem::path& dir) {
    std::error_code ec;
    if (dir.empty() || !std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
        error_message_ = "Directory not found: " + dir.string();
        return false;
    }

    const std::filesystem::path canonical_dir = std::filesystem::weakly_canonical(dir, ec);
    const std::filesystem::path target_dir = ec ? dir : canonical_dir;

    std::vector<FileBrowserEntry> dirs;
    std::vector<FileBrowserEntry> files;

    std::filesystem::directory_iterator it(
        target_dir,
        std::filesystem::directory_options::skip_permission_denied,
        ec);
    if (ec) {
        error_message_ = "Cannot read directory: " + ec.message();
        return false;
    }

    for (const auto& entry : it) {
        std::error_code entry_ec;
        const bool is_dir = entry.is_directory(entry_ec);
        if (entry_ec) {
            continue;
        }
        const std::string filename = entry.path().filename().string();
        if (filename.empty()) {
            continue;
        }
        if (!show_all_files_ && filename[0] == '.') {
            continue;
        }

        if (is_dir) {
            dirs.push_back(FileBrowserEntry{filename, entry.path(), true, 0});
        } else if (show_all_files_ || is_supported_image_extension(entry.path())) {
            const auto sz = entry.file_size(entry_ec);
            files.push_back(FileBrowserEntry{filename, entry.path(), false, entry_ec ? 0 : sz});
        }
    }

    const auto by_name_ci = [](const FileBrowserEntry& a, const FileBrowserEntry& b) {
        return to_lower_ascii(a.name) < to_lower_ascii(b.name);
    };
    std::sort(dirs.begin(), dirs.end(), by_name_ci);
    std::sort(files.begin(), files.end(), by_name_ci);

    all_entries_.clear();
    all_entries_.reserve(dirs.size() + files.size());
    all_entries_.insert(all_entries_.end(),
                        std::make_move_iterator(dirs.begin()),
                        std::make_move_iterator(dirs.end()));
    all_entries_.insert(all_entries_.end(),
                        std::make_move_iterator(files.begin()),
                        std::make_move_iterator(files.end()));

    current_dir_ = target_dir;
    filter_query_.clear();
    error_message_.clear();
    rebuild_filtered_entries();
    return true;
}

void FileBrowserState::rebuild_filtered_entries() {
    entries_.clear();
    if (filter_query_.empty()) {
        entries_ = all_entries_;
    } else {
        const std::string q_lower = to_lower_ascii(filter_query_);
        for (const auto& entry : all_entries_) {
            if (to_lower_ascii(entry.name).find(q_lower) != std::string::npos) {
                entries_.push_back(entry);
            }
        }
    }

    if (entries_.empty()) {
        selected_index_.reset();
        selected_file_.clear();
    } else {
        select_entry(0);
    }
}

bool FileBrowserState::navigate_up() {
    if (!current_dir_.has_parent_path()) {
        return false;
    }
    const auto parent = current_dir_.parent_path();
    if (parent == current_dir_) {
        return false;
    }
    return navigate_to(parent);
}

void FileBrowserState::refresh() {
    if (!current_dir_.empty()) {
        navigate_to(current_dir_);
    }
}

void FileBrowserState::select_entry(std::size_t index) {
    if (index >= entries_.size()) {
        return;
    }
    selected_index_ = index;
    if (!entries_[index].isDirectory) {
        selected_file_ = entries_[index].path;
        error_message_.clear();
    } else {
        selected_file_.clear();
    }
}

void FileBrowserState::move_selection(int delta) {
    if (entries_.empty()) {
        selected_index_.reset();
        selected_file_.clear();
        return;
    }
    const int current = selected_index_.has_value()
        ? static_cast<int>(*selected_index_)
        : 0;
    const int max_idx = static_cast<int>(entries_.size()) - 1;
    const int next = std::clamp(current + delta, 0, max_idx);
    select_entry(static_cast<std::size_t>(next));
}

bool FileBrowserState::activate_entry(std::size_t index) {
    if (index >= entries_.size()) {
        return false;
    }
    const FileBrowserEntry target = entries_[index];
    if (target.isDirectory) {
        navigate_to(target.path);
        return false;
    }
    selected_index_ = index;
    selected_file_ = target.path;
    error_message_.clear();
    return true;
}

void FileBrowserState::set_show_all_files(bool show_all) {
    if (show_all_files_ != show_all) {
        show_all_files_ = show_all;
        refresh();
    }
}

bool FileBrowserState::show_all_files() const {
    return show_all_files_;
}

void FileBrowserState::set_filter_query(const std::string& query) {
    if (filter_query_ != query) {
        filter_query_ = query;
        rebuild_filtered_entries();
    }
}

void FileBrowserState::clear_filter_query() {
    if (!filter_query_.empty()) {
        filter_query_.clear();
        rebuild_filtered_entries();
    }
}

const std::string& FileBrowserState::filter_query() const {
    return filter_query_;
}

const std::filesystem::path& FileBrowserState::current_dir() const {
    return current_dir_;
}

const std::vector<FileBrowserEntry>& FileBrowserState::entries() const {
    return entries_;
}

std::optional<std::size_t> FileBrowserState::selected_index() const {
    return selected_index_;
}

const std::filesystem::path& FileBrowserState::selected_file() const {
    return selected_file_;
}

const std::string& FileBrowserState::error_message() const {
    return error_message_;
}

void FileBrowserState::set_error_message(const std::string& msg) {
    error_message_ = msg;
}

void FileBrowserState::clear_error_message() {
    error_message_.clear();
}

// -----------------------------------------------------------------------------
// LibraryCatalogState
// -----------------------------------------------------------------------------

namespace {

std::vector<InlayImageSlot> default_inlay_slots() {
    return {
        {"Front Cover", "Primary Jewel Case Booklet Front", mycds::library::ArtworkRole::FrontCover, 0},
        {"Back Inlay", "Tray Card & Tracklist Artwork", mycds::library::ArtworkRole::BackInlay, 0},
        {"Booklet Spread", "Inside Liner Notes & Credits", mycds::library::ArtworkRole::Booklet, 0},
        {"CD Disc Art", "Compact Disc Silkscreen Label", mycds::library::ArtworkRole::DiscArt, 0}
    };
}

std::string find_track_title(const std::vector<mycds::TrackMetadata>& meta, int track_number) {
    for (const auto& tm : meta) {
        if (tm.trackNumber == track_number) {
            return tm.title;
        }
    }
    return {};
}

std::string iso_date_prefix(std::string_view iso) {
    if (iso.size() >= 10) {
        return std::string(iso.substr(0, 10));
    }
    return std::string(iso);
}

int compute_relevance_score(const LibraryEntry& entry, const std::string& query_lower) {
    if (query_lower.empty()) {
        return 1;
    }

    int score = 0;
    const std::string artist_l = to_lower_ascii(entry.artist);
    const std::string album_l = to_lower_ascii(entry.album);

    if (artist_l == query_lower || album_l == query_lower) {
        score += 100;
    } else {
        if (artist_l.find(query_lower) != std::string::npos) {
            score += 40;
        }
        if (album_l.find(query_lower) != std::string::npos) {
            score += 50;
        }
    }

    for (const auto& trk : entry.tracks) {
        if (to_lower_ascii(trk.title).find(query_lower) != std::string::npos) {
            score += 20;
        }
    }
    return score;
}

} // namespace

LibraryEntry library_entry_from_disc_record(
    const mycds::library::DiscRecord& record,
    std::string_view library_id) {
    LibraryEntry entry{};
    entry.discUid = record.discUid;
    entry.libraryId = std::string(library_id);
    entry.kind = record.kind;
    entry.artist = record.discMetadata.performer;
    entry.album = record.discMetadata.title;
    entry.releaseYear = record.discMetadata.releaseYear;
    entry.year = record.discMetadata.releaseYear.value_or(0);
    entry.genre = record.discMetadata.genre;
    entry.addedDate = iso_date_prefix(record.addedAtIso);

    entry.tracks.reserve(record.tracks.size());
    for (const auto& trk : record.tracks) {
        const std::int64_t sectors =
            (trk.endLba > trk.index01Lba) ? (trk.endLba - trk.index01Lba) : 0;
        const int duration_sec = static_cast<int>(
            sectors / static_cast<std::int64_t>(mycds::AudioFormat::kSectorsPerSecond));
        entry.tracks.push_back(TrackInfo{
            .number = trk.number,
            .duration_seconds = duration_sec,
            .title = find_track_title(record.trackMetadata, trk.number),
        });
    }

    entry.inlaySlots.reserve(record.artworks.size());
    for (const auto& art : record.artworks) {
        if (art.role == mycds::library::ArtworkRole::FrontCover) {
            entry.hasFrontCover = true;
        }
        entry.inlaySlots.push_back(InlayImageSlot{
            .label = art.label,
            .subtitle = art.subtitle,
            .role = art.role,
            .index = art.index,
        });
    }

    entry.editorialSources.reserve(record.editorialArticles.size());
    for (const auto& ed : record.editorialArticles) {
        entry.editorialSources.push_back(EditorialSource{
            .sourceName = ed.sourceName,
            .text = ed.text,
        });
    }

    return entry;
}

LibraryCatalogState::LibraryCatalogState() {
    const auto mock_lib = mycds::library::create_default_mock_library();
    load_from_library(*mock_lib, nullptr);
}

LibraryCatalogState::LibraryCatalogState(std::vector<LibraryEntry> entries)
    : entries_(std::move(entries)) {}

void LibraryCatalogState::load_from_library(
    const mycds::library::ILibrary& library,
    mycds::library::LibraryMetadataCache* cache) {
    if (cache != nullptr) {
        const auto sync_res = cache->syncFromLibrary(library);
        load_from_snapshot(sync_res.snapshot);
        return;
    }

    const auto info = library.getLibraryInfo();
    const auto [rev, revisions] = library.listDiscRevisions();
    std::vector<std::string> uids;
    uids.reserve(revisions.size());
    for (const auto& r : revisions) {
        uids.push_back(r.discUid);
    }

    mycds::library::LibraryCacheSnapshot snapshot{};
    snapshot.libraryInfo = info;
    snapshot.catalogRevision = rev;
    if (!uids.empty()) {
        snapshot.discs = library.readDiscMetaBatch(uids);
    }
    load_from_snapshot(snapshot);
}

void LibraryCatalogState::load_from_snapshot(const mycds::library::LibraryCacheSnapshot& snapshot) {
    library_id_ = snapshot.libraryInfo.libraryId;
    library_name_ = snapshot.libraryInfo.displayName;
    library_online_ = snapshot.libraryInfo.online;
    catalog_revision_ = snapshot.catalogRevision;

    entries_.clear();
    entries_.reserve(snapshot.discs.size());
    for (const auto& disc : snapshot.discs) {
        entries_.push_back(library_entry_from_disc_record(disc, library_id_));
    }

    // Keep ordering deterministic by artist then album when loading from map-backed libraries.
    std::stable_sort(entries_.begin(), entries_.end(),
                     [](const LibraryEntry& a, const LibraryEntry& b) {
                         const std::string aa = to_lower_ascii(a.artist);
                         const std::string ba = to_lower_ascii(b.artist);
                         if (aa != ba) return aa < ba;
                         return to_lower_ascii(a.album) < to_lower_ascii(b.album);
                     });

    if (selected_index_.has_value() && *selected_index_ >= entries_.size()) {
        selected_index_.reset();
    }
}

void LibraryCatalogState::load_from_snapshots(
    const std::vector<mycds::library::LibraryCacheSnapshot>& snapshots) {
    library_id_ = "__all__";
    library_name_ = "All Libraries";
    library_online_ = false;
    catalog_revision_ = 0;

    entries_.clear();
    for (const auto& snapshot : snapshots) {
        library_online_ = library_online_ || snapshot.libraryInfo.online;
        const std::string& owner_id = snapshot.libraryInfo.libraryId;
        for (const auto& disc : snapshot.discs) {
            entries_.push_back(library_entry_from_disc_record(disc, owner_id));
        }
    }

    std::stable_sort(entries_.begin(), entries_.end(),
                     [](const LibraryEntry& a, const LibraryEntry& b) {
                         const std::string aa = to_lower_ascii(a.artist);
                         const std::string ba = to_lower_ascii(b.artist);
                         if (aa != ba) return aa < ba;
                         return to_lower_ascii(a.album) < to_lower_ascii(b.album);
                     });

    if (selected_index_.has_value() && *selected_index_ >= entries_.size()) {
        selected_index_.reset();
    }
}

const std::vector<LibraryEntry>& LibraryCatalogState::entries() const noexcept {
    return entries_;
}

const LibraryEntry* LibraryCatalogState::find_by_disc_uid(std::string_view disc_uid) const noexcept {
    for (const auto& entry : entries_) {
        if (entry.discUid == disc_uid) {
            return &entry;
        }
    }
    return nullptr;
}

const LibraryEntry* LibraryCatalogState::find_by_album(std::string_view artist,
                                                       std::string_view album) const {
    const std::string artist_l = to_lower_ascii(artist);
    const std::string album_l = to_lower_ascii(album);

    for (const auto& entry : entries_) {
        if (to_lower_ascii(entry.album) == album_l &&
            (artist_l.empty() || to_lower_ascii(entry.artist) == artist_l)) {
            return &entry;
        }
    }
    for (const auto& entry : entries_) {
        if (to_lower_ascii(entry.album) == album_l ||
            (!album_l.empty() &&
             album_l.find(to_lower_ascii(entry.album)) != std::string::npos &&
             artist_l.find(to_lower_ascii(entry.artist)) != std::string::npos)) {
            return &entry;
        }
    }
    return nullptr;
}

const std::string& LibraryCatalogState::library_id() const noexcept {
    return library_id_;
}

const std::string& LibraryCatalogState::library_name() const noexcept {
    return library_name_;
}

bool LibraryCatalogState::library_online() const noexcept {
    return library_online_;
}

std::uint64_t LibraryCatalogState::catalog_revision() const noexcept {
    return catalog_revision_;
}

void LibraryCatalogState::set_search_query(const std::string& query) {
    search_query_ = query;
    if (search_query_.empty()) {
        selected_index_.reset();
    } else {
        selected_index_ = 0;
    }
}

const std::string& LibraryCatalogState::search_query() const {
    return search_query_;
}

void LibraryCatalogState::set_genre_filter(const std::string& genre) {
    genre_filter_ = genre;
    if (search_query_.empty()) {
        selected_index_.reset();
    } else {
        selected_index_ = 0;
    }
}

const std::string& LibraryCatalogState::genre_filter() const {
    return genre_filter_;
}

void LibraryCatalogState::set_sort_mode(LibrarySortMode mode) {
    sort_mode_ = mode;
    if (search_query_.empty()) {
        selected_index_.reset();
    } else {
        selected_index_ = 0;
    }
}

LibrarySortMode LibraryCatalogState::sort_mode() const {
    return sort_mode_;
}

std::vector<std::string> LibraryCatalogState::available_genres() const {
    std::set<std::string> unique_genres;
    for (const auto& entry : entries_) {
        if (!entry.genre.empty()) {
            unique_genres.insert(entry.genre);
        }
    }
    return std::vector<std::string>(unique_genres.begin(), unique_genres.end());
}

std::vector<const LibraryEntry*> LibraryCatalogState::filtered_entries() const {
    const std::string query_lower = to_lower_ascii(search_query_);

    struct ScoredEntry {
        const LibraryEntry* entry;
        int score;
        std::size_t originalIndex;
    };

    std::vector<ScoredEntry> matches;
    matches.reserve(entries_.size());

    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const auto& entry = entries_[i];
        if (!genre_filter_.empty() && entry.genre != genre_filter_) {
            continue;
        }
        const int score = compute_relevance_score(entry, query_lower);
        if (score <= 0) {
            continue;
        }
        matches.push_back(ScoredEntry{&entry, score, i});
    }

    std::stable_sort(matches.begin(), matches.end(),
                     [this](const ScoredEntry& a, const ScoredEntry& b) {
                         switch (sort_mode_) {
                             case LibrarySortMode::Relevance:
                                 if (a.score != b.score) {
                                     return a.score > b.score;
                                 }
                                 return a.originalIndex < b.originalIndex;
                             case LibrarySortMode::YearNewest:
                                 if (a.entry->year != b.entry->year) {
                                     return a.entry->year > b.entry->year;
                                 }
                                 return a.originalIndex < b.originalIndex;
                             case LibrarySortMode::YearOldest:
                                 if (a.entry->year != b.entry->year) {
                                     return a.entry->year < b.entry->year;
                                 }
                                 return a.originalIndex < b.originalIndex;
                             case LibrarySortMode::RecentlyAdded:
                                 if (a.entry->addedDate != b.entry->addedDate) {
                                     return a.entry->addedDate > b.entry->addedDate;
                                 }
                                 return a.originalIndex < b.originalIndex;
                         }
                         return a.originalIndex < b.originalIndex;
                     });

    std::vector<const LibraryEntry*> result;
    result.reserve(matches.size());
    for (const auto& m : matches) {
        result.push_back(m.entry);
    }
    return result;
}

void LibraryCatalogState::set_selected_index(std::size_t index) {
    selected_index_ = index;
}

void LibraryCatalogState::clear_selection() {
    selected_index_.reset();
}

std::optional<std::size_t> LibraryCatalogState::selected_index() const {
    return selected_index_;
}

// -----------------------------------------------------------------------------
// DiskInfoState
// -----------------------------------------------------------------------------

DiskInfoState::DiskInfoState()
    : inlay_slots_(default_inlay_slots()) {}

void DiskInfoState::sync_from_entry(const LibraryEntry* entry) {
    if (entry == nullptr) {
        if (!synced_disc_uid_.empty() || !synced_album_.empty()) {
            synced_disc_uid_.clear();
            synced_artist_.clear();
            synced_album_.clear();
            synced_release_year_.reset();
            synced_editorial_sources_.clear();
            inlay_slots_ = default_inlay_slots();
            active_inlay_index_ = 0;
        }
        return;
    }

    const bool disc_changed =
        (synced_disc_uid_ != entry->discUid) ||
        (synced_artist_ != entry->artist) ||
        (synced_album_ != entry->album);

    synced_disc_uid_ = entry->discUid;
    synced_artist_ = entry->artist;
    synced_album_ = entry->album;
    synced_release_year_ = entry->releaseYear.has_value()
        ? entry->releaseYear
        : (entry->year > 0 ? std::optional<int>(entry->year) : std::nullopt);
    synced_editorial_sources_ = entry->editorialSources;
    inlay_slots_ = entry->inlaySlots.empty() ? default_inlay_slots() : entry->inlaySlots;

    if (disc_changed || active_inlay_index_ >= inlay_slots_.size()) {
        active_inlay_index_ = 0;
    }
}

void DiskInfoState::next_inlay() {
    if (!inlay_slots_.empty()) {
        active_inlay_index_ = (active_inlay_index_ + 1) % inlay_slots_.size();
    }
}

void DiskInfoState::prev_inlay() {
    if (!inlay_slots_.empty()) {
        active_inlay_index_ = (active_inlay_index_ + inlay_slots_.size() - 1) % inlay_slots_.size();
    }
}

std::size_t DiskInfoState::active_inlay_index() const {
    return active_inlay_index_;
}

const std::vector<InlayImageSlot>& DiskInfoState::inlay_slots() const {
    return inlay_slots_;
}

void DiskInfoState::set_active_source_index(std::size_t index) {
    active_source_index_ = index;
}

std::size_t DiskInfoState::active_source_index() const {
    return active_source_index_;
}

std::optional<int> DiskInfoState::release_year_for_album(const std::string& artist,
                                                         const std::string& album) const {
    if (!synced_album_.empty() &&
        to_lower_ascii(synced_album_) == to_lower_ascii(album) &&
        (artist.empty() || to_lower_ascii(synced_artist_) == to_lower_ascii(artist))) {
        return synced_release_year_;
    }
    return std::nullopt;
}

std::vector<EditorialSource> DiskInfoState::editorial_sources_for_album(const std::string& artist,
                                                                        const std::string& album) const {
    if (!synced_editorial_sources_.empty() &&
        to_lower_ascii(synced_album_) == to_lower_ascii(album) &&
        (artist.empty() || to_lower_ascii(synced_artist_) == to_lower_ascii(artist))) {
        return synced_editorial_sources_;
    }

    return {
        {
            "Wikipedia",
            "Album: " + album + "\nArtist: " + artist + "\n\n"
            "No cached Wikipedia article is available for this disc yet. "
            "Online metadata and editorial fetching will populate this section when connected."
        },
        {
            "Music Magazines",
            "No magazine reviews or retrospective articles are currently cached for \"" + album + "\"."
        },
        {
            "Liner Notes",
            "Disc loaded in player: " + artist + " - " + album + "."
        }
    };
}

// -----------------------------------------------------------------------------
// Settings & UI State Persistence
// -----------------------------------------------------------------------------

namespace {

std::filesystem::path config_file_path(const char* filename, const char* fallback_name) {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && xdg[0] != '\0') {
        return std::filesystem::path(xdg) / "mycds" / filename;
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        return std::filesystem::path(home) / ".config" / "mycds" / filename;
    }
    return std::filesystem::path(fallback_name);
}

} // namespace

std::filesystem::path default_settings_path() {
    return config_file_path("settings.json", "mycds_settings.json");
}

std::filesystem::path default_ui_state_path() {
    return config_file_path("state.json", "mycds_state.json");
}

AppSettings load_app_settings(const std::filesystem::path& path) {
    AppSettings settings;
    std::ifstream in(path);
    if (!in.is_open()) {
        return settings;
    }

    std::ostringstream ss;
    ss << in.rdbuf();
    const auto parsed = parse_json(ss.str());
    if (!parsed.has_value() || !parsed->is_object()) {
        return settings;
    }
    const JsonValue& root = *parsed;

    settings.play_when_started = root.get_bool("play_when_started").value_or(settings.play_when_started);
    settings.auto_play_on_disc_load = root.get_bool("auto_play_on_disc_load").value_or(settings.auto_play_on_disc_load);
    settings.show_playlist = root.get_bool("show_playlist").value_or(settings.show_playlist);
    settings.show_cd_cover = root.get_bool("show_cd_cover").value_or(settings.show_cd_cover);
    settings.borderless_window = root.get_bool("borderless_window").value_or(settings.borderless_window);

    if (const auto layout_str = root.get_string("layout_mode")) {
        if (*layout_str == "horizontal") settings.layout_mode = LayoutMode::Horizontal;
        else if (*layout_str == "vertical") settings.layout_mode = LayoutMode::Vertical;
        else if (*layout_str == "dynamic") settings.layout_mode = LayoutMode::Dynamic;
    }

    if (const auto browser_str = root.get_string("file_browser_view")) {
        if (*browser_str == "icons") settings.file_browser_view = FileBrowserViewMode::Icons;
        else if (*browser_str == "list") settings.file_browser_view = FileBrowserViewMode::List;
    }

    if (const auto library_str = root.get_string("library_view")) {
        if (*library_str == "covers") settings.library_view = LibraryViewMode::Covers;
        else if (*library_str == "list") settings.library_view = LibraryViewMode::List;
    }

    if (const auto engine_str = root.get_string("ui_engine"); engine_str && !engine_str->empty()) {
        settings.ui_engine = std::string(*engine_str);
    }

    if (const auto theme_str = root.get_string("theme"); theme_str && !theme_str->empty()) {
        settings.theme_id = std::string(*theme_str);
        settings.theme = (*theme_str == "light") ? AppTheme::Light : AppTheme::Dark;
    }

    if (const auto font_str = root.get_string("font")) {
        if (*font_str == "roboto_medium") settings.font = AppFont::RobotoMedium;
        else if (*font_str == "droid_sans") settings.font = AppFont::DroidSans;
        else if (*font_str == "cousine") settings.font = AppFont::Cousine;
        else if (*font_str == "karla") settings.font = AppFont::Karla;
        else if (*font_str == "pixel_operator") settings.font = AppFont::PixelOperator;
        else if (*font_str == "default") settings.font = AppFont::Default;
    }

    if (const auto size_str = root.get_string("font_size")) {
        if (*size_str == "small") settings.font_size = AppFontSize::Small;
        else if (*size_str == "medium") settings.font_size = AppFontSize::Medium;
        else if (*size_str == "large") settings.font_size = AppFontSize::Large;
        else if (*size_str == "extra_large") settings.font_size = AppFontSize::ExtraLarge;
        else if (*size_str == "normal") settings.font_size = AppFontSize::Normal;
    }

    if (const auto scale_num = root.get_number("ui_scale_percent")) {
        settings.ui_scale_percent = normalize_ui_scale_percent(static_cast<int>(std::llround(*scale_num)));
    }

    if (const auto active_lib = root.get_string("active_library_id")) {
        settings.active_library_id = std::string(*active_lib);
    }

    if (const JsonValue* libs_arr = root.find("libraries"); libs_arr && libs_arr->is_array()) {
        std::vector<ConfiguredLibrary> parsed;
        parsed.reserve(libs_arr->array_val.size());
        for (const auto& item : libs_arr->array_val) {
            if (!item.is_object()) continue;
            ConfiguredLibrary cfg{};
            if (const auto id = item.get_string("libraryId")) cfg.library_id = std::string(*id);
            if (const auto type_str = item.get_string("type")) {
                cfg.type = mycds::library::parse_library_type(*type_str)
                    .value_or(mycds::library::LibraryType::LocalFilesystem);
            }
            if (const auto p = item.get_string("path")) cfg.path = std::string(*p);
            if (const auto name = item.get_string("displayName")) cfg.display_name = std::string(*name);
            cfg.enabled = item.get_bool("enabled").value_or(true);
            cfg.import_enabled = item.get_bool("import").value_or(false);
            if (!cfg.path.empty() || cfg.type == mycds::library::LibraryType::Mock) {
                parsed.push_back(std::move(cfg));
            }
        }
        settings.libraries = std::move(parsed);
    }

    return settings;
}

bool save_app_settings(const std::filesystem::path& path, const AppSettings& settings) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            return false;
        }
    }

    std::ofstream out(path, std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }

    const char* layout_str = "dynamic";
    switch (settings.layout_mode) {
        case LayoutMode::Dynamic:    layout_str = "dynamic"; break;
        case LayoutMode::Horizontal: layout_str = "horizontal"; break;
        case LayoutMode::Vertical:   layout_str = "vertical"; break;
    }

    const char* browser_view_str =
        (settings.file_browser_view == FileBrowserViewMode::Icons) ? "icons" : "list";
    const char* library_view_str =
        (settings.library_view == LibraryViewMode::Covers) ? "covers" : "list";
    std::string theme_str = settings.theme_id;
    if (theme_str.empty() || (theme_str == "dark" && settings.theme == AppTheme::Light)) {
        theme_str = (settings.theme == AppTheme::Light) ? "light" : "dark";
    }
    const std::string engine_str = !settings.ui_engine.empty()
        ? settings.ui_engine
        : "hifi_rack";
    const char* font_str = "default";
    switch (settings.font) {
        case AppFont::Default:       font_str = "default"; break;
        case AppFont::RobotoMedium:  font_str = "roboto_medium"; break;
        case AppFont::DroidSans:     font_str = "droid_sans"; break;
        case AppFont::Cousine:       font_str = "cousine"; break;
        case AppFont::Karla:         font_str = "karla"; break;
        case AppFont::PixelOperator: font_str = "pixel_operator"; break;
    }
    const char* font_size_str = "normal";
    switch (settings.font_size) {
        case AppFontSize::Small:      font_size_str = "small"; break;
        case AppFontSize::Normal:     font_size_str = "normal"; break;
        case AppFontSize::Medium:     font_size_str = "medium"; break;
        case AppFontSize::Large:      font_size_str = "large"; break;
        case AppFontSize::ExtraLarge: font_size_str = "extra_large"; break;
    }

    mycds::library::JsonValue root = mycds::library::JsonValue::make_object();
    root.object_val["play_when_started"] = mycds::library::JsonValue::make_bool(settings.play_when_started);
    root.object_val["auto_play_on_disc_load"] = mycds::library::JsonValue::make_bool(settings.auto_play_on_disc_load);
    root.object_val["layout_mode"] = mycds::library::JsonValue::make_string(layout_str);
    root.object_val["show_playlist"] = mycds::library::JsonValue::make_bool(settings.show_playlist);
    root.object_val["show_cd_cover"] = mycds::library::JsonValue::make_bool(settings.show_cd_cover);
    root.object_val["borderless_window"] = mycds::library::JsonValue::make_bool(settings.borderless_window);
    root.object_val["ui_engine"] = mycds::library::JsonValue::make_string(engine_str);
    root.object_val["theme"] = mycds::library::JsonValue::make_string(theme_str);
    root.object_val["font"] = mycds::library::JsonValue::make_string(font_str);
    root.object_val["font_size"] = mycds::library::JsonValue::make_string(font_size_str);
    root.object_val["ui_scale_percent"] = mycds::library::JsonValue::make_int(normalize_ui_scale_percent(settings.ui_scale_percent));
    root.object_val["file_browser_view"] = mycds::library::JsonValue::make_string(browser_view_str);
    root.object_val["library_view"] = mycds::library::JsonValue::make_string(library_view_str);
    root.object_val["active_library_id"] = mycds::library::JsonValue::make_string(settings.active_library_id);

    if (settings.libraries.has_value()) {
        mycds::library::JsonValue libs_arr = mycds::library::JsonValue::make_array();
        for (const auto& cfg : *settings.libraries) {
            mycds::library::JsonValue item = mycds::library::JsonValue::make_object();
            item.object_val["libraryId"] = mycds::library::JsonValue::make_string(cfg.library_id);
            item.object_val["type"] = mycds::library::JsonValue::make_string(mycds::library::to_string(cfg.type));
            item.object_val["path"] = mycds::library::JsonValue::make_string(cfg.path);
            item.object_val["displayName"] = mycds::library::JsonValue::make_string(cfg.display_name);
            item.object_val["enabled"] = mycds::library::JsonValue::make_bool(cfg.enabled);
            item.object_val["import"] = mycds::library::JsonValue::make_bool(cfg.import_enabled);
            libs_arr.array_val.push_back(std::move(item));
        }
        root.object_val["libraries"] = std::move(libs_arr);
    }

    out << mycds::library::serialize_json(root);
    return out.good();
}

std::string to_lower_utf8(std::string_view text) {
    std::string out;
    out.reserve(text.size());

    std::size_t i = 0;
    while (i < text.size()) {
        const unsigned char b0 = static_cast<unsigned char>(text[i]);
        if (b0 < 0x80) {
            out.push_back(static_cast<char>(lowercase_codepoint(b0)));
            ++i;
            continue;
        }
        if ((b0 & 0xE0) == 0xC0 && i + 1 < text.size()) {
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            if ((b1 & 0xC0) == 0x80) {
                const std::uint32_t cp =
                    (static_cast<std::uint32_t>(b0 & 0x1F) << 6) |
                    static_cast<std::uint32_t>(b1 & 0x3F);
                append_utf8(out, lowercase_codepoint(cp));
                i += 2;
                continue;
            }
        } else if ((b0 & 0xF0) == 0xE0 && i + 2 < text.size()) {
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(text[i + 2]);
            if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
                const std::uint32_t cp =
                    (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
                    (static_cast<std::uint32_t>(b1 & 0x3F) << 6) |
                    static_cast<std::uint32_t>(b2 & 0x3F);
                append_utf8(out, lowercase_codepoint(cp));
                i += 3;
                continue;
            }
        } else if ((b0 & 0xF8) == 0xF0 && i + 3 < text.size()) {
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(text[i + 2]);
            const unsigned char b3 = static_cast<unsigned char>(text[i + 3]);
            if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
                const std::uint32_t cp =
                    (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
                    (static_cast<std::uint32_t>(b1 & 0x3F) << 12) |
                    (static_cast<std::uint32_t>(b2 & 0x3F) << 6) |
                    static_cast<std::uint32_t>(b3 & 0x3F);
                append_utf8(out, lowercase_codepoint(cp));
                i += 4;
                continue;
            }
        }
        out.push_back(text[i]);
        ++i;
    }
    return out;
}

std::optional<double> parse_seek_time_seconds(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }
    if (text.empty()) {
        return std::nullopt;
    }

    auto parse_non_neg_double = [](std::string_view s) -> std::optional<double> {
        if (s.empty() || s.front() == '-' || s.front() == '+') {
            return std::nullopt;
        }
        try {
            std::size_t idx = 0;
            const std::string str(s);
            const double val = std::stod(str, &idx);
            if (idx != str.size() || val < 0.0) {
                return std::nullopt;
            }
            return val;
        } catch (...) {
            return std::nullopt;
        }
    };

    const std::size_t first_colon = text.find(':');
    if (first_colon == std::string_view::npos) {
        return parse_non_neg_double(text);
    }

    const std::size_t second_colon = text.find(':', first_colon + 1);
    if (second_colon == std::string_view::npos) {
        const auto mins = parse_non_neg_double(text.substr(0, first_colon));
        const auto secs = parse_non_neg_double(text.substr(first_colon + 1));
        if (!mins || !secs || *secs >= 60.0) {
            return std::nullopt;
        }
        return (*mins * 60.0) + *secs;
    }

    if (text.find(':', second_colon + 1) != std::string_view::npos) {
        return std::nullopt;
    }
    const auto hrs = parse_non_neg_double(text.substr(0, first_colon));
    const auto mins = parse_non_neg_double(text.substr(first_colon + 1, second_colon - first_colon - 1));
    const auto secs = parse_non_neg_double(text.substr(second_colon + 1));
    if (!hrs || !mins || !secs || *mins >= 60.0 || *secs >= 60.0) {
        return std::nullopt;
    }
    return (*hrs * 3600.0) + (*mins * 60.0) + *secs;
}

PersistentUiState load_ui_state(const std::filesystem::path& path) {
    PersistentUiState state;
    std::ifstream in(path);
    if (!in.is_open()) {
        return state;
    }

    std::ostringstream ss;
    ss << in.rdbuf();
    const auto parsed = parse_json(ss.str());
    if (!parsed.has_value() || !parsed->is_object()) {
        return state;
    }
    const JsonValue& root = *parsed;

    const std::string_view screen_str = root.get_string("last_eject_screen").value_or("cd");
    if (screen_str == "image_file") {
        state.last_eject_screen = EjectMenuScreen::ImageFile;
    } else if (screen_str == "library") {
        state.last_eject_screen = EjectMenuScreen::Library;
    } else if (screen_str == "disk_info") {
        state.last_eject_screen = EjectMenuScreen::DiskInfo;
    } else if (screen_str == "settings") {
        state.last_eject_screen = EjectMenuScreen::Settings;
    } else if (screen_str == "about") {
        state.last_eject_screen = EjectMenuScreen::About;
    } else {
        state.last_eject_screen = EjectMenuScreen::Cd;
    }

    if (const auto s = root.get_string("last_visited_dir")) state.last_visited_dir = std::string(*s);
    if (const auto s = root.get_string("last_cd_rom")) state.last_cd_rom = std::string(*s);
    if (const auto s = root.get_string("last_source_path")) state.last_source_path = std::string(*s);
    state.last_source_is_device = root.get_bool("last_source_is_device").value_or(false);
    state.last_track = std::max(1, static_cast<int>(std::llround(root.get_number("last_track").value_or(1.0))));
    state.last_position_seconds = std::max(0.0, root.get_number("last_position_seconds").value_or(0.0));
    return state;
}

bool save_ui_state(const std::filesystem::path& path, const PersistentUiState& state) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            return false;
        }
    }

    std::ofstream out(path, std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }

    const char* screen_str = "cd";
    switch (state.last_eject_screen) {
        case EjectMenuScreen::Cd:        screen_str = "cd"; break;
        case EjectMenuScreen::ImageFile: screen_str = "image_file"; break;
        case EjectMenuScreen::Library:   screen_str = "library"; break;
        case EjectMenuScreen::DiskInfo:  screen_str = "disk_info"; break;
        case EjectMenuScreen::Settings:  screen_str = "settings"; break;
        case EjectMenuScreen::About:     screen_str = "about"; break;
    }

    JsonObjectWriter writer;
    writer.set_string("last_eject_screen", screen_str);
    writer.set_string("last_visited_dir", state.last_visited_dir);
    writer.set_string("last_cd_rom", state.last_cd_rom);
    writer.set_string("last_source_path", state.last_source_path);
    writer.set_bool("last_source_is_device", state.last_source_is_device);
    writer.set_int("last_track", state.last_track);
    writer.set_number("last_position_seconds", state.last_position_seconds);

    out << writer.to_string();
    return out.good();
}

} // namespace mycds::gui
