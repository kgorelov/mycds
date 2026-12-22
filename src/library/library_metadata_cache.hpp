#pragma once

#include "library/library.hpp"
#include "library/library_types.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mycds::library {

/// Returns `$XDG_CACHE_HOME/mycds/library`, falling back to `$HOME/.cache/mycds/library`
/// or `./.cache/mycds/library`.
[[nodiscard]] std::filesystem::path default_library_cache_root();

struct LibraryCacheSnapshot {
    LibraryInfo libraryInfo{};
    std::uint64_t catalogRevision{0};
    std::string lastSyncedAtIso{};
    std::vector<DiscRecord> discs{};
    std::vector<PlaylistSummary> playlists{};
};

struct LibraryCacheDelta {
    bool upToDate{false};
    std::vector<std::string> missingOrStaleDiscUids{};
    std::vector<std::string> deletedDiscUids{};
};

struct LibrarySyncResult {
    LibraryCacheSnapshot snapshot{};
    bool fromOfflineFallback{false};
    bool skippedBecauseUpToDate{false};
    std::size_t fetchedDiscCount{0};
    std::size_t deletedDiscCount{0};
};

/// Local metadata & thumbnail cache under `<cache_root>/<library_id>/`.
/// Never caches disc audio payloads.
class LibraryMetadataCache {
public:
    explicit LibraryMetadataCache(
        std::string library_id,
        std::filesystem::path cache_root = default_library_cache_root());

    [[nodiscard]] const std::string& libraryId() const noexcept { return library_id_; }
    [[nodiscard]] const std::filesystem::path& cacheDir() const noexcept { return cache_dir_; }
    [[nodiscard]] std::filesystem::path libraryMetaPath() const;
    [[nodiscard]] std::filesystem::path catalogCachePath() const;
    [[nodiscard]] std::filesystem::path thumbsDir() const;

    /// Returns the cache file path for a specific artwork variant (e.g.
    /// `thumbs/<disc_uid>/front_cover_0_256.jpg` or `front_0_256.jpg`).
    [[nodiscard]] std::filesystem::path thumbnailPath(
        std::string_view discUid,
        ArtworkRole role,
        std::uint32_t index,
        ArtworkVariant variant,
        std::string_view extension = ".jpg") const;

    /// Loads cached snapshot from disk; returns std::nullopt if absent or corrupt.
    [[nodiscard]] std::optional<LibraryCacheSnapshot> loadCachedSnapshot() const;

    /// Atomically persists `library_meta.json` and `catalog_cache.json`.
    void saveSnapshot(const LibraryCacheSnapshot& snapshot) const;

    /// Pure revision diff between an optional local snapshot and remote revisions.
    [[nodiscard]] static LibraryCacheDelta computeDelta(
        const LibraryCacheSnapshot* cached,
        std::uint64_t remoteCatalogRevision,
        const std::vector<DiscRevisionEntry>& remoteRevisions);

    /// Executes the two-phase incremental sync protocol against `library`:
    ///   1. Fetches `listDiscRevisions()`.
    ///   2. If revision matches local cache, returns cached snapshot with 0 disc reads.
    ///   3. Otherwise batch-fetches only missing/stale discs via `readDiscMetaBatch()`,
    ///      prunes deleted discs, refreshes playlists, and persists atomically.
    ///   4. If the library throws `LibraryErrorKind::Offline` and a cached snapshot exists,
    ///      returns the cached snapshot with `fromOfflineFallback = true` and `online = false`.
    [[nodiscard]] LibrarySyncResult syncFromLibrary(
        const ILibrary& library,
        std::size_t batchSize = 50) const;

    /// Atomically stores a fetched thumbnail payload in `thumbs/<disc_uid>/`.
    std::filesystem::path storeCachedThumbnail(
        std::string_view discUid,
        ArtworkRole role,
        std::uint32_t index,
        ArtworkVariant variant,
        std::span<const std::byte> data,
        std::string_view extension = ".jpg") const;

    /// Checks whether a cached thumbnail exists for the given slot (returns path if found).
    [[nodiscard]] std::optional<std::filesystem::path> findCachedThumbnail(
        std::string_view discUid,
        ArtworkRole role,
        std::uint32_t index,
        ArtworkVariant variant) const;

    /// Removes all cached metadata and thumbnails for this library.
    void clear() const;

private:
    std::string library_id_;
    std::filesystem::path cache_dir_;
};

} // namespace mycds::library
