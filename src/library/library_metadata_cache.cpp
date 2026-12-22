#include "library/library_metadata_cache.hpp"

#include "library/library_error.hpp"
#include "library/library_json.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace mycds::library {

namespace {

std::string sanitize_cache_component(std::string_view raw) {
    if (raw.empty() || raw == "." || raw == "..") {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "Invalid cache path component: '" + std::string(raw) + "'");
    }
    std::string out;
    out.reserve(raw.size());
    for (const unsigned char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('_');
        }
    }
    if (out == "." || out == "..") {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "Invalid sanitized cache path component: '" + out + "'");
    }
    return out;
}

std::string role_filename_prefix(ArtworkRole role) {
    switch (role) {
        case ArtworkRole::FrontCover: return "front";
        case ArtworkRole::BackInlay: return "back";
        case ArtworkRole::Booklet: return "booklet";
        case ArtworkRole::DiscArt: return "disc";
        case ArtworkRole::Matrix: return "matrix";
        case ArtworkRole::Other: return "other";
    }
    return "other";
}

std::string variant_size_suffix(ArtworkVariant variant) {
    switch (variant) {
        case ArtworkVariant::ThumbnailSmall: return "256";
        case ArtworkVariant::ThumbnailMedium: return "512";
        case ArtworkVariant::Original: return "orig";
    }
    return "orig";
}

std::string normalize_extension(std::string_view ext) {
    if (ext.empty()) {
        return ".jpg";
    }
    if (ext.front() == '.') {
        return std::string(ext);
    }
    return "." + std::string(ext);
}

std::optional<std::string> read_text_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return std::nullopt;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    if (!in.good() && !in.eof()) {
        return std::nullopt;
    }
    return ss.str();
}

} // namespace

std::filesystem::path default_library_cache_root() {
    namespace fs = std::filesystem;
    if (const char* xdg_cache = std::getenv("XDG_CACHE_HOME"); xdg_cache && xdg_cache[0] != '\0') {
        return fs::path(xdg_cache) / "mycds" / "library";
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        return fs::path(home) / ".cache" / "mycds" / "library";
    }
    return fs::current_path() / ".cache" / "mycds" / "library";
}

LibraryMetadataCache::LibraryMetadataCache(
    std::string library_id,
    std::filesystem::path cache_root)
    : library_id_(std::move(library_id)),
      cache_dir_(std::move(cache_root) / sanitize_cache_component(library_id_)) {}

std::filesystem::path LibraryMetadataCache::libraryMetaPath() const {
    return cache_dir_ / "library_meta.json";
}

std::filesystem::path LibraryMetadataCache::catalogCachePath() const {
    return cache_dir_ / "catalog_cache.json";
}

std::filesystem::path LibraryMetadataCache::thumbsDir() const {
    return cache_dir_ / "thumbs";
}

std::filesystem::path LibraryMetadataCache::thumbnailPath(
    std::string_view discUid,
    ArtworkRole role,
    std::uint32_t index,
    ArtworkVariant variant,
    std::string_view extension) const {
    const std::string filename =
        role_filename_prefix(role) + "_" +
        std::to_string(index) + "_" +
        variant_size_suffix(variant) +
        normalize_extension(extension);
    return thumbsDir() / sanitize_cache_component(discUid) / filename;
}

std::optional<LibraryCacheSnapshot> LibraryMetadataCache::loadCachedSnapshot() const {
    const auto catalog_text = read_text_file(catalogCachePath());
    if (!catalog_text.has_value()) {
        return std::nullopt;
    }

    const auto catalog_json = parse_json(*catalog_text);
    if (!catalog_json.has_value() || catalog_json->type != JsonValue::Type::Object) {
        return std::nullopt;
    }

    try {
        LibraryCacheSnapshot snapshot{};
        snapshot.catalogRevision = catalog_json->get_uint("catalogRevision").value_or(0);
        if (const auto s = catalog_json->get_string("lastSyncedAtIso")) {
            snapshot.lastSyncedAtIso = std::string(*s);
        }

        if (const JsonValue* discs_arr = catalog_json->get_array("discs")) {
            snapshot.discs.reserve(discs_arr->array_val.size());
            for (const auto& elem : discs_arr->array_val) {
                snapshot.discs.push_back(disc_record_from_json(elem));
            }
        }

        if (const JsonValue* playlists_arr = catalog_json->get_array("playlists")) {
            snapshot.playlists.reserve(playlists_arr->array_val.size());
            for (const auto& elem : playlists_arr->array_val) {
                snapshot.playlists.push_back(playlist_summary_from_json(elem));
            }
        }

        // Load optional companion library_meta.json.
        if (const auto meta_text = read_text_file(libraryMetaPath())) {
            if (const auto meta_json = parse_json(*meta_text);
                meta_json.has_value() && meta_json->type == JsonValue::Type::Object) {
                if (const JsonValue* info_obj = meta_json->get_object("libraryInfo")) {
                    snapshot.libraryInfo = library_info_from_json(*info_obj);
                }
            }
        }
        if (snapshot.libraryInfo.libraryId.empty()) {
            snapshot.libraryInfo.libraryId = library_id_;
        }
        return snapshot;
    } catch (...) {
        // Treat corrupt cache files as a cache miss so sync rebuilds cleanly.
        return std::nullopt;
    }
}

void LibraryMetadataCache::saveSnapshot(const LibraryCacheSnapshot& snapshot) const {
    // 1. Write library_meta.json
    JsonValue meta_root = JsonValue::make_object();
    meta_root.object_val["schemaVersion"] = JsonValue::make_uint(1);
    meta_root.object_val["lastKnownRevision"] = JsonValue::make_uint(snapshot.catalogRevision);
    meta_root.object_val["lastSyncedAtIso"] = JsonValue::make_string(snapshot.lastSyncedAtIso);
    meta_root.object_val["libraryInfo"] = to_json(snapshot.libraryInfo);
    atomic_write_file(libraryMetaPath(), serialize_json(meta_root));

    // 2. Write catalog_cache.json
    JsonValue catalog_root = JsonValue::make_object();
    catalog_root.object_val["schemaVersion"] = JsonValue::make_uint(1);
    catalog_root.object_val["libraryId"] = JsonValue::make_string(library_id_);
    catalog_root.object_val["catalogRevision"] = JsonValue::make_uint(snapshot.catalogRevision);
    catalog_root.object_val["lastSyncedAtIso"] = JsonValue::make_string(snapshot.lastSyncedAtIso);

    JsonValue discs_arr = JsonValue::make_array();
    discs_arr.array_val.reserve(snapshot.discs.size());
    for (const auto& disc : snapshot.discs) {
        discs_arr.array_val.push_back(to_json(disc));
    }
    catalog_root.object_val["discs"] = std::move(discs_arr);

    JsonValue playlists_arr = JsonValue::make_array();
    playlists_arr.array_val.reserve(snapshot.playlists.size());
    for (const auto& pl : snapshot.playlists) {
        playlists_arr.array_val.push_back(to_json(pl));
    }
    catalog_root.object_val["playlists"] = std::move(playlists_arr);

    atomic_write_file(catalogCachePath(), serialize_json(catalog_root));
}

LibraryCacheDelta LibraryMetadataCache::computeDelta(
    const LibraryCacheSnapshot* cached,
    std::uint64_t remoteCatalogRevision,
    const std::vector<DiscRevisionEntry>& remoteRevisions) {
    LibraryCacheDelta delta{};
    if (cached != nullptr && cached->catalogRevision == remoteCatalogRevision) {
        delta.upToDate = true;
        return delta;
    }

    std::unordered_map<std::string_view, const DiscRecord*> cached_by_uid;
    if (cached != nullptr) {
        cached_by_uid.reserve(cached->discs.size());
        for (const auto& disc : cached->discs) {
            cached_by_uid.emplace(disc.discUid, &disc);
        }
    }

    std::unordered_set<std::string_view> remote_uids;
    remote_uids.reserve(remoteRevisions.size());
    for (const auto& rev : remoteRevisions) {
        remote_uids.insert(rev.discUid);
        const auto it = cached_by_uid.find(rev.discUid);
        if (it == cached_by_uid.end() ||
            it->second->metaRevision != rev.metaRevision ||
            it->second->artworkRevision != rev.artworkRevision) {
            delta.missingOrStaleDiscUids.push_back(rev.discUid);
        }
    }

    if (cached != nullptr) {
        for (const auto& disc : cached->discs) {
            if (remote_uids.find(disc.discUid) == remote_uids.end()) {
                delta.deletedDiscUids.push_back(disc.discUid);
            }
        }
    }

    return delta;
}

LibrarySyncResult LibraryMetadataCache::syncFromLibrary(
    const ILibrary& library,
    std::size_t batchSize) const {
    if (batchSize == 0) {
        batchSize = 50;
    }

    std::optional<LibraryCacheSnapshot> cached = loadCachedSnapshot();
    LibraryInfo info{};
    std::pair<std::uint64_t, std::vector<DiscRevisionEntry>> rev_pair{};
    try {
        info = library.getLibraryInfo();
        if (!info.online) {
            throw LibraryError(
                LibraryErrorKind::Offline,
                "Library '" + library_id_ + "' is currently offline");
        }
        rev_pair = library.listDiscRevisions();
    } catch (const LibraryError& err) {
        if (err.kind() == LibraryErrorKind::Offline && cached.has_value()) {
            LibrarySyncResult fallback{};
            fallback.snapshot = std::move(*cached);
            fallback.snapshot.libraryInfo.online = false;
            fallback.fromOfflineFallback = true;
            return fallback;
        }
        throw;
    }

    const std::uint64_t remote_rev = rev_pair.first;
    const auto& remote_revisions = rev_pair.second;
    const LibraryCacheDelta delta = computeDelta(
        cached.has_value() ? &(*cached) : nullptr,
        remote_rev,
        remote_revisions);

    if (delta.upToDate && cached.has_value()) {
        LibrarySyncResult res{};
        res.snapshot = std::move(*cached);
        res.snapshot.libraryInfo = info;
        res.skippedBecauseUpToDate = true;
        return res;
    }

    // Build updated disc map preserving unchanged cached records.
    std::map<std::string, DiscRecord> merged_discs;
    if (cached.has_value()) {
        std::unordered_set<std::string_view> deleted_set(
            delta.deletedDiscUids.begin(),
            delta.deletedDiscUids.end());
        for (auto& disc : cached->discs) {
            if (deleted_set.find(disc.discUid) == deleted_set.end()) {
                merged_discs.emplace(disc.discUid, std::move(disc));
            }
        }
    }

    // Fetch missing or stale discs in bounded batches.
    std::size_t fetched_count = 0;
    for (std::size_t offset = 0; offset < delta.missingOrStaleDiscUids.size(); offset += batchSize) {
        const std::size_t count = std::min(batchSize, delta.missingOrStaleDiscUids.size() - offset);
        std::span<const std::string> chunk(
            delta.missingOrStaleDiscUids.data() + offset,
            count);
        std::vector<DiscRecord> batch = library.readDiscMetaBatch(chunk);
        fetched_count += batch.size();
        for (auto& rec : batch) {
            merged_discs[rec.discUid] = std::move(rec);
        }
    }

    LibraryCacheSnapshot updated{};
    updated.libraryInfo = info;
    updated.libraryInfo.catalogRevision = remote_rev;
    updated.catalogRevision = remote_rev;
    updated.lastSyncedAtIso = current_utc_iso8601();
    updated.discs.reserve(merged_discs.size());
    for (auto& [uid, rec] : merged_discs) {
        (void)uid;
        updated.discs.push_back(std::move(rec));
    }
    updated.playlists = library.listPlaylists();

    saveSnapshot(updated);

    // Clean up cached thumbnails for discs that were deleted from the library.
    for (const auto& deleted_uid : delta.deletedDiscUids) {
        std::error_code ec;
        std::filesystem::remove_all(thumbsDir() / sanitize_cache_component(deleted_uid), ec);
    }

    LibrarySyncResult result{};
    result.snapshot = std::move(updated);
    result.fetchedDiscCount = fetched_count;
    result.deletedDiscCount = delta.deletedDiscUids.size();
    return result;
}

std::filesystem::path LibraryMetadataCache::storeCachedThumbnail(
    std::string_view discUid,
    ArtworkRole role,
    std::uint32_t index,
    ArtworkVariant variant,
    std::span<const std::byte> data,
    std::string_view extension) const {
    const std::filesystem::path dest = thumbnailPath(discUid, role, index, variant, extension);
    atomic_write_bytes(dest, data);
    return dest;
}

std::optional<std::filesystem::path> LibraryMetadataCache::findCachedThumbnail(
    std::string_view discUid,
    ArtworkRole role,
    std::uint32_t index,
    ArtworkVariant variant) const {
    static constexpr std::string_view kExtensions[] = {".jpg", ".jpeg", ".png", ".webp"};
    for (const std::string_view ext : kExtensions) {
        const std::filesystem::path candidate = thumbnailPath(discUid, role, index, variant, ext);
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec) &&
            std::filesystem::is_regular_file(candidate, ec)) {
            return candidate;
        }
    }
    return std::nullopt;
}

void LibraryMetadataCache::clear() const {
    std::error_code ec;
    std::filesystem::remove_all(cache_dir_, ec);
}

} // namespace mycds::library
