#pragma once

#include "library/library.hpp"
#include "library/library_types.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace mycds::library {

struct RescanReport {
    std::uint64_t newCatalogRevision{0};
    std::size_t discCount{0};
    std::size_t playlistCount{0};
    std::size_t skippedCorruptCount{0};
};

enum class LocalLibraryPathStatus {
    DoesNotExist,
    NotADirectory,
    ExistingLibrary,
    EmptyDirectory,
    NonEmptyOtherDirectory
};

struct LocalLibraryPathInspection {
    LocalLibraryPathStatus status{LocalLibraryPathStatus::DoesNotExist};
    std::string existingLibraryId{};
    std::string existingDisplayName{};
    std::string detail{};
};

/// Inspects a filesystem path to determine whether it is an existing MyCDs
/// library, an empty directory eligible for initialization, a non-empty non-library
/// directory, or invalid/missing.
[[nodiscard]] LocalLibraryPathInspection inspect_local_library_path(
    const std::filesystem::path& path);

/// Sanitizes a single UTF-8 directory/file component for cross-OS drives (POSIX/exFAT/NTFS):
/// replaces `/ \ : * ? " < > |` and control chars, trims trailing dots/spaces, and caps
/// UTF-8-safe length to 180 bytes.
[[nodiscard]] std::string sanitize_path_component(
    std::string_view input,
    std::string_view fallback = "Unknown");

/// Local filesystem ILibrary implementation following doc/library_spec.md:
///   <root>/.mycds/{library.json, catalog.json, lock, staging/<tx_id>/}
///   <root>/Playlists/<slug>__<short_id>.json
///   <root>/<Artist>/<YYYY - Album>[ (<Edition>)]/{disc.json, disc.cue/toc, disc.bin/flac, cover.jpg, .thumbs/}
class LocalLibrary final : public ILibrary {
public:
    /// Initializes a brand-new local library at `root_path`.
    /// Throws LibraryError(AlreadyExists) if `.mycds/library.json` already exists.
    static std::unique_ptr<LocalLibrary> create(
        const std::filesystem::path& root_path,
        std::string_view display_name);

    /// Opens an existing local library at `root_path`.
    /// Throws LibraryError(Offline) if `root_path` does not exist.
    /// Automatically purges orphaned staging directories older than `orphan_ttl`.
    static std::unique_ptr<LocalLibrary> open(
        const std::filesystem::path& root_path,
        bool read_only = false,
        std::chrono::seconds orphan_ttl = std::chrono::hours(24));

    /// Opens an existing library at `root_path`, or initializes one if absent.
    static std::unique_ptr<LocalLibrary> openOrCreate(
        const std::filesystem::path& root_path,
        std::string_view display_name = "Local CD Library");

    ~LocalLibrary() override = default;

    [[nodiscard]] const std::filesystem::path& rootPath() const noexcept { return root_path_; }

    /// Rebuilds `.mycds/catalog.json` by scanning `<root>` for `disc.json` manifests
    /// and `Playlists/*.json`. Increments `catalogRevision` atomically.
    RescanReport rescan();

    /// Removes inactive staging transaction directories older than `ttl`.
    std::size_t cleanupOrphanStaging(std::chrono::seconds ttl = std::chrono::hours(24));

    /// Default in-memory TTL for cached `.mycds/catalog.json` metadata.
    static constexpr std::chrono::milliseconds kDefaultCatalogCacheTtl{std::chrono::seconds(60)};

    /// Sets the in-memory TTL for cached `.mycds/catalog.json` metadata.
    void setCatalogCacheTtl(std::chrono::milliseconds ttl) noexcept;

    /// Forces the next catalog read to re-check `.mycds/catalog.json` on disk.
    void invalidateCatalogCache() noexcept;

    /// Number of times `.mycds/catalog.json` has been read & parsed from disk (for diagnostics/tests).
    [[nodiscard]] std::uint64_t catalogDiskReadCount() const noexcept;

    // --- ILibrary Identity & Health ---
    [[nodiscard]] LibraryInfo getLibraryInfo() const override;

    // --- Fast Discovery & Metadata Reads ---
    std::pair<std::uint64_t, std::vector<DiscRevisionEntry>> listDiscRevisions() const override;
    std::vector<DiscSummary> listDiscs() const override;
    std::vector<DiscSummary> findDiscsByToc(std::string_view tocSignature) const override;
    DiscRecord readDiscMeta(std::string_view discUid) const override;
    std::vector<DiscRecord> readDiscMetaBatch(
        std::span<const std::string> discUids) const override;

    // --- Unified Artwork & Thumbnail Reads ---
    std::vector<ArtworkPayload> readDiscImages(
        std::string_view discUid,
        const ArtworkQuery& query = {}) const override;

    // --- Disc Data & Playback Integration ---
    std::shared_ptr<ILibraryRandomAccessStream> openDiscFileStream(
        std::string_view discUid,
        std::string_view logicalFilename) const override;

    std::unique_ptr<mycds::DiscSource> openDiscSource(
        std::string_view discUid,
        std::string_view preferredFormatId = {}) const override;

    // --- Playlists (Read) ---
    std::vector<PlaylistSummary> listPlaylists() const override;
    Playlist readPlaylist(std::string_view playlistId) const override;

    // --- Transactional Staging & Mutation ---
    TransactionId beginTransaction() override;

    std::string createDisc(
        const TransactionId& tx,
        const DiscCreateParams& params) override;

    void writeDiscDataFile(
        const TransactionId& tx,
        std::string_view discUid,
        std::string_view logicalFilename,
        ILibraryRandomAccessStream& sourceStream) override;

    void registerDiscDataFormat(
        const TransactionId& tx,
        std::string_view discUid,
        const DiscDataFormat& format) override;

    void writeDiscMeta(
        const TransactionId& tx,
        std::string_view discUid,
        const DiscMetadataUpdate& metadata) override;

    ArtworkDescriptor putDiscImage(
        const TransactionId& tx,
        std::string_view discUid,
        const ArtworkWriteRequest& request) override;

    void removeDiscImage(
        const TransactionId& tx,
        std::string_view discUid,
        ArtworkRole role,
        std::uint32_t index) override;

    void deleteDisc(
        const TransactionId& tx,
        std::string_view discUid) override;

    std::string putPlaylist(
        const TransactionId& tx,
        const Playlist& playlist) override;

    void deletePlaylist(
        const TransactionId& tx,
        std::string_view playlistId) override;

    std::uint64_t commitTransaction(const TransactionId& tx) override;
    void abortTransaction(const TransactionId& tx) noexcept override;

private:
    struct CatalogDiscEntry {
        std::string relDir{};
        DiscSummary summary{};
    };

    struct CatalogPlaylistEntry {
        std::string relPath{};
        PlaylistSummary summary{};
    };

    struct Catalog {
        std::uint64_t catalogRevision{0};
        std::map<std::string, CatalogDiscEntry> discs{};
        std::map<std::string, CatalogPlaylistEntry> playlists{};
    };

    struct StagedDiscOp {
        bool isCreate{false};
        bool isDelete{false};
        bool allowDuplicateToc{false};
        bool metaDirty{false};
        bool artworkDirty{false};
        std::uint64_t observedMetaRevision{0};
        std::uint64_t observedArtworkRevision{0};
        DiscRecord record{};
        std::filesystem::path stagingDir{};
        std::vector<std::string> stagedDataFiles{};
        std::vector<std::string> removedRelFiles{};
    };

    struct StagedPlaylistOp {
        bool isDelete{false};
        bool existedAtBase{false};
        std::uint64_t observedRevision{0};
        Playlist playlist{};
    };

    struct TransactionState {
        std::string txId{};
        std::uint64_t baseCatalogRevision{0};
        std::filesystem::path stagingDir{};
        std::map<std::string, StagedDiscOp> discOps{};
        std::map<std::string, StagedPlaylistOp> playlistOps{};
    };

    LocalLibrary(std::filesystem::path root_path, LibraryInfo info, bool read_only);

    [[nodiscard]] std::filesystem::path controlDir() const;
    [[nodiscard]] std::filesystem::path libraryManifestPath() const;
    [[nodiscard]] std::filesystem::path catalogPath() const;
    [[nodiscard]] std::filesystem::path lockPath() const;
    [[nodiscard]] std::filesystem::path stagingRootDir() const;
    [[nodiscard]] std::filesystem::path playlistsDir() const;

    struct CatalogFileStamp {
        bool valid{false};
        std::uint64_t dev{0};
        std::uint64_t ino{0};
        std::uint64_t size{0};
        std::int64_t mtimeSec{0};
        std::int64_t mtimeNsec{0};

        bool operator==(const CatalogFileStamp&) const = default;
    };

    void ensureRootExists() const;
    void ensureWritable() const;
    Catalog loadCatalogFromDisk(bool bypass_cache = false) const;
    void saveCatalogToDisk(const Catalog& catalog) const;
    void checkDiscUniqueness(
        const Catalog& catalog,
        const std::string& candidateUid,
        const std::string& tocSignature,
        const std::string& edition,
        bool allowDuplicateToc) const;
    TransactionState& requireTransactionLocked(const TransactionId& tx);
    StagedDiscOp& ensureStagedDiscLocked(TransactionState& st, std::string_view discUid);
    void persistTxManifest(const TransactionState& st) const;
    std::string allocateUniqueDiscRelDir(
        const Catalog& catalog,
        const std::map<std::string, std::string>& reserved_rel_dirs,
        const DiscRecord& record) const;
    std::string allocatePlaylistRelPath(const Playlist& playlist) const;
    void validateStagedDiscSource(const StagedDiscOp& op, const CatalogDiscEntry* existing) const;
    void purgeStagingDirNoThrow(const std::filesystem::path& dir) noexcept;

    std::filesystem::path root_path_;
    mutable std::mutex mutex_{};
    LibraryInfo info_{};
    std::map<std::string, TransactionState> transactions_{};

    mutable std::mutex cache_mutex_{};
    mutable bool cache_valid_{false};
    mutable Catalog cached_catalog_{};
    mutable CatalogFileStamp cached_stamp_{};
    mutable std::chrono::steady_clock::time_point cached_at_{};
    mutable std::chrono::milliseconds cache_ttl_{kDefaultCatalogCacheTtl};
    mutable std::uint64_t catalog_disk_reads_{0};
};

} // namespace mycds::library
