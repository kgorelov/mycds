#pragma once

#include "library/library_types.hpp"
#include "library/random_access_stream.hpp"
#include "source/disc_source.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mycds::library {

class ILibrary {
public:
    virtual ~ILibrary() = default;

    // --- Library Identity & Health ---
    [[nodiscard]] virtual LibraryInfo getLibraryInfo() const = 0;

    // --- Fast Discovery & Metadata Reads ---
    /// Lightweight O(1) revision listing for cache synchronization.
    virtual std::pair<std::uint64_t, std::vector<DiscRevisionEntry>> listDiscRevisions() const = 0;

    /// Lists compact summaries for all committed discs in the library.
    virtual std::vector<DiscSummary> listDiscs() const = 0;

    /// Returns any committed discs matching the given canonical tocSignature (fast O(1) index lookup).
    virtual std::vector<DiscSummary> findDiscsByToc(std::string_view tocSignature) const = 0;

    /// Fetches full DiscRecord (layout, track list, CDDB metadata, artwork inventory, articles).
    virtual DiscRecord readDiscMeta(std::string_view discUid) const = 0;

    /// Batch metadata fetch for missing/stale discs during incremental cache sync.
    virtual std::vector<DiscRecord> readDiscMetaBatch(
        std::span<const std::string> discUids) const = 0;

    // --- Unified Artwork & Thumbnail Reads ---
    /// Unified image reader. To read only the primary front cover thumbnail:
    ///   readDiscImages(uid, {.role = ArtworkRole::FrontCover,
    ///                        .variant = ArtworkVariant::ThumbnailSmall,
    ///                        .maxCount = 1});
    virtual std::vector<ArtworkPayload> readDiscImages(
        std::string_view discUid,
        const ArtworkQuery& query = {}) const = 0;

    // --- Disc Data & Playback Integration ---
    /// Opens a byte-level random-access stream to a disc's descriptor or audio file
    /// (supports reading from any offset; backs MirageStream and CueImageSource).
    virtual std::shared_ptr<ILibraryRandomAccessStream> openDiscFileStream(
        std::string_view discUid,
        std::string_view logicalFilename) const = 0;

    /// Opens a playable mycds::DiscSource for the specified disc (optionally selecting formatId).
    /// Throws LibraryError(InvalidArgument) if disc.kind == DiscKind::MetadataOnly.
    virtual std::unique_ptr<mycds::DiscSource> openDiscSource(
        std::string_view discUid,
        std::string_view preferredFormatId = {}) const = 0;

    // --- Playlists (Read) ---
    virtual std::vector<PlaylistSummary> listPlaylists() const = 0;
    virtual Playlist readPlaylist(std::string_view playlistId) const = 0;

    // --- Transactional Staging & Mutation ---
    virtual TransactionId beginTransaction() = 0;

    /// Computes deterministic UUIDv5 DiscUid, performs fast pre-flight duplicate check against
    /// the catalog (throwing LibraryError(AlreadyExists, existingUid) before audio data upload),
    /// and initializes the disc in the staging area.
    virtual std::string createDisc(
        const TransactionId& tx,
        const DiscCreateParams& params) = 0;

    /// Streams or writes a disc descriptor/audio backing file into staging.
    virtual void writeDiscDataFile(
        const TransactionId& tx,
        std::string_view discUid,
        std::string_view logicalFilename,
        ILibraryRandomAccessStream& sourceStream) = 0;

    virtual void registerDiscDataFormat(
        const TransactionId& tx,
        std::string_view discUid,
        const DiscDataFormat& format) = 0;

    /// Updates structured disc/track metadata and editorial articles in staging.
    virtual void writeDiscMeta(
        const TransactionId& tx,
        std::string_view discUid,
        const DiscMetadataUpdate& metadata) = 0;

    /// Unified image writer: stages original image and auto-generates ThumbnailSmall & ThumbnailMedium.
    virtual ArtworkDescriptor putDiscImage(
        const TransactionId& tx,
        std::string_view discUid,
        const ArtworkWriteRequest& request) = 0;

    virtual void removeDiscImage(
        const TransactionId& tx,
        std::string_view discUid,
        ArtworkRole role,
        std::uint32_t index) = 0;

    virtual void deleteDisc(
        const TransactionId& tx,
        std::string_view discUid) = 0;

    /// Creates or updates a playlist in staging (if playlist.summary.playlistId is empty, assigns a new UUID).
    virtual std::string putPlaylist(
        const TransactionId& tx,
        const Playlist& playlist) = 0;

    virtual void deletePlaylist(
        const TransactionId& tx,
        std::string_view playlistId) = 0;

    /// Validates staged entities, checks optimistic concurrency, atomically publishes changes,
    /// and increments catalogRevision. Returns the new catalogRevision.
    virtual std::uint64_t commitTransaction(const TransactionId& tx) = 0;

    /// Discards all staged files for tx without affecting committed state.
    virtual void abortTransaction(const TransactionId& tx) noexcept = 0;
};

} // namespace mycds::library
