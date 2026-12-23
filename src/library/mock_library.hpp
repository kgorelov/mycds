#pragma once

#include "library/library.hpp"
#include "library/library_types.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace mycds::library {

/// Thread-safe in-memory ILibrary implementation supporting MetadataOnly discs,
/// playlists, artwork storage, deterministic UUIDv5 DiscUid generation,
/// pre-flight & commit-time deduplication, and optimistic-concurrency transactions.
class MockLibrary final : public ILibrary {
public:
    explicit MockLibrary(
        std::string library_id = "00000000-0000-4000-8000-000000000001",
        std::string display_name = "Mock Library");

    // --- Test & Configuration Controls ---
    void setOnline(bool online);
    void setReadOnly(bool read_only);

    /// Overrides addedAtIso on an already-committed disc (used by fixture builders
    /// to preserve deterministic RecentlyAdded ordering without extending ILibrary).
    void setDiscAddedAtIsoForFixture(std::string_view discUid, std::string iso_timestamp);

    /// Attaches an in-memory file payload readable via openDiscFileStream().
    void putFixtureFile(
        std::string_view discUid,
        std::string_view logicalFilename,
        std::vector<std::byte> bytes);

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
    struct ArtworkKey {
        ArtworkRole role{ArtworkRole::FrontCover};
        std::uint32_t index{0};

        auto operator<=>(const ArtworkKey&) const = default;
    };

    struct StoredArtwork {
        ArtworkDescriptor descriptor{};
        std::vector<std::byte> original{};
        std::vector<std::byte> thumbSmall{};
        std::vector<std::byte> thumbMedium{};
    };

    struct CommittedDisc {
        DiscRecord record{};
        std::map<ArtworkKey, StoredArtwork> artworks{};
        std::map<std::string, std::vector<std::byte>> files{};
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
        std::map<ArtworkKey, StoredArtwork> artworks{};
        std::map<std::string, std::vector<std::byte>> files{};
    };

    struct StagedPlaylistOp {
        bool isDelete{false};
        std::uint64_t observedRevision{0};
        bool existedAtBase{false};
        Playlist playlist{};
    };

    struct TransactionState {
        std::uint64_t baseCatalogRevision{0};
        std::map<std::string, StagedDiscOp> discOps{};
        std::map<std::string, StagedPlaylistOp> playlistOps{};
    };

    void ensureOnlineLocked() const;
    void ensureWritableLocked() const;
    TransactionState& requireTransactionLocked(const TransactionId& tx);
    StagedDiscOp& ensureStagedDiscLocked(TransactionState& st, std::string_view discUid);
    void checkDiscUniquenessLocked(
        const std::map<std::string, CommittedDisc>& committed,
        const std::string& candidateUid,
        const std::string& tocSignature,
        const std::string& edition,
        bool allowDuplicateToc,
        const std::string* ignoreUid = nullptr) const;
    void syncArtworkListLocked(DiscRecord& record, const std::map<ArtworkKey, StoredArtwork>& artMap) const;

    mutable std::mutex mutex_{};
    LibraryInfo info_{};
    std::uint64_t nextTxCounter_{0};
    std::uint64_t nextPlaylistCounter_{0};
    std::map<std::string, CommittedDisc> discs_{};
    std::map<std::string, Playlist> playlists_{};
    std::map<std::string, TransactionState> transactions_{};
};

/// Creates a MockLibrary populated with the standard MyCDs sample catalog
/// (7 albums including Cyrillic metadata, editorial articles, artwork slot
/// descriptors, and a sample playlist).
[[nodiscard]] std::shared_ptr<MockLibrary> create_default_mock_library(
    std::string library_id = "00000000-0000-4000-8000-000000000001",
    std::string display_name = "Sample Mock Library");

} // namespace mycds::library
