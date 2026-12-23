#include "library/mock_library.hpp"

#include "library/disc_identity.hpp"
#include "library/library_error.hpp"
#include "library/library_json.hpp"

#include <algorithm>
#include <cstring>
#include <set>
#include <sstream>

namespace mycds::library {

namespace {

class MemoryRandomAccessStream final : public ILibraryRandomAccessStream {
public:
    MemoryRandomAccessStream(std::string logical_name, std::vector<std::byte> bytes)
        : logical_name_(std::move(logical_name)),
          bytes_(std::move(bytes)) {}

    std::string logicalName() const override { return logical_name_; }
    std::uint64_t size() const noexcept override { return static_cast<std::uint64_t>(bytes_.size()); }

    std::size_t readAt(std::uint64_t byteOffset, std::span<std::byte> destination) override {
        if (byteOffset >= bytes_.size() || destination.empty()) {
            return 0;
        }
        const std::size_t available = bytes_.size() - static_cast<std::size_t>(byteOffset);
        const std::size_t to_copy = std::min(available, destination.size());
        std::memcpy(destination.data(), bytes_.data() + static_cast<std::size_t>(byteOffset), to_copy);
        return to_copy;
    }

private:
    std::string logical_name_;
    std::vector<std::byte> bytes_;
};

std::string make_synthetic_playlist_uuid(std::uint64_t counter) {
    return uuid_v5("5e9f41c0-8b2d-4c11-9d4e-1a2b3c4d5e6f", "playlist:" + std::to_string(counter));
}

std::vector<std::byte> read_entire_stream(ILibraryRandomAccessStream& stream) {
    const std::uint64_t sz = stream.size();
    std::vector<std::byte> data(static_cast<std::size_t>(sz));
    std::uint64_t offset = 0;
    while (offset < sz) {
        const std::size_t chunk = stream.readAt(
            offset,
            std::span<std::byte>(data.data() + static_cast<std::size_t>(offset),
                                 static_cast<std::size_t>(sz - offset)));
        if (chunk == 0) {
            data.resize(static_cast<std::size_t>(offset));
            break;
        }
        offset += static_cast<std::uint64_t>(chunk);
    }
    return data;
}

std::vector<std::byte> make_placeholder_artwork_bytes(std::string_view tag) {
    const std::string payload = "MYCDS_MOCK_ART:" + std::string(tag);
    std::vector<std::byte> bytes(payload.size());
    std::memcpy(bytes.data(), payload.data(), payload.size());
    return bytes;
}

struct FixtureTrackSpec {
    int number;
    int duration_seconds;
    const char* title;
};

DiscCreateParams make_fixture_params(
    const char* performer,
    const char* title,
    int year,
    const char* genre,
    const std::vector<FixtureTrackSpec>& track_specs,
    std::vector<EditorialArticle> articles = {}) {
    DiscCreateParams params{};
    params.kind = DiscKind::MetadataOnly;
    params.metadata.discMetadata.performer = performer;
    params.metadata.discMetadata.title = title;
    params.metadata.discMetadata.genre = genre;
    params.metadata.discMetadata.releaseYear = year;
    params.metadata.discMetadata.databaseProvider = "mock-fixture";
    params.metadata.editorialArticles = std::move(articles);

    std::int64_t cursor_lba = 0;
    const std::int64_t sps = static_cast<std::int64_t>(mycds::AudioFormat::kSectorsPerSecond);
    for (const auto& ts : track_specs) {
        const std::int64_t len_sectors = static_cast<std::int64_t>(ts.duration_seconds) * sps;
        params.tracks.push_back(mycds::TrackInfo{
            .number = ts.number,
            .type = mycds::TrackType::Audio,
            .startLba = cursor_lba,
            .endLba = cursor_lba + len_sectors,
            .index01Lba = cursor_lba,
            .indexes = {mycds::IndexInfo{
                .trackNumber = ts.number,
                .number = 1,
                .lba = cursor_lba,
                .explicitFromSource = true,
            }},
        });
        params.metadata.trackMetadata.push_back(mycds::TrackMetadata{
            .trackNumber = ts.number,
            .title = ts.title,
        });
        cursor_lba += len_sectors;
    }

    params.discInfo = mycds::DiscInfo{
        .firstTrack = track_specs.empty() ? 0 : track_specs.front().number,
        .lastTrack = track_specs.empty() ? 0 : track_specs.back().number,
        .startLba = 0,
        .endLba = cursor_lba,
        .sessions = 1,
        .rawStartSector = 0,
        .rawEndSector = cursor_lba,
    };
    return params;
}

void attach_default_artwork_slots(
    MockLibrary& lib,
    const TransactionId& tx,
    const std::string& disc_uid,
    const std::string& album_title) {
    struct SlotSeed {
        ArtworkRole role;
        std::uint32_t index;
        const char* label;
        const char* subtitle;
    };
    static constexpr SlotSeed kSlots[] = {
        {ArtworkRole::FrontCover, 0, "Front Cover", "Primary Jewel Case Booklet Front"},
        {ArtworkRole::BackInlay, 0, "Back Inlay", "Tray Card & Tracklist Artwork"},
        {ArtworkRole::Booklet, 0, "Booklet Spread", "Inside Liner Notes & Credits"},
        {ArtworkRole::DiscArt, 0, "CD Disc Art", "Compact Disc Silkscreen Label"},
    };
    for (const auto& s : kSlots) {
        const auto bytes = make_placeholder_artwork_bytes(album_title + ":" + s.label);
        lib.putDiscImage(tx, disc_uid, ArtworkWriteRequest{
            .role = s.role,
            .index = s.index,
            .label = s.label,
            .subtitle = s.subtitle,
            .mimeType = "image/jpeg",
            .data = bytes,
        });
    }
}

} // namespace

MockLibrary::MockLibrary(std::string library_id, std::string display_name) {
    info_.libraryId = std::move(library_id);
    info_.displayName = std::move(display_name);
    info_.type = LibraryType::Mock;
    info_.readOnly = false;
    info_.online = true;
    info_.catalogRevision = 0;
    info_.uriOrPath = "mock://" + info_.libraryId;
}

void MockLibrary::setOnline(bool online) {
    std::lock_guard<std::mutex> lock(mutex_);
    info_.online = online;
}

void MockLibrary::setReadOnly(bool read_only) {
    std::lock_guard<std::mutex> lock(mutex_);
    info_.readOnly = read_only;
}

void MockLibrary::setDiscAddedAtIsoForFixture(std::string_view discUid, std::string iso_timestamp) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = discs_.find(std::string(discUid));
    if (it != discs_.end()) {
        it->second.record.addedAtIso = iso_timestamp;
        it->second.record.updatedAtIso = std::move(iso_timestamp);
    }
}

void MockLibrary::putFixtureFile(
    std::string_view discUid,
    std::string_view logicalFilename,
    std::vector<std::byte> bytes) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = discs_.find(std::string(discUid));
    if (it == discs_.end()) {
        throw LibraryError(LibraryErrorKind::NotFound, "Disc not found: " + std::string(discUid));
    }
    it->second.files[std::string(logicalFilename)] = std::move(bytes);
}

void MockLibrary::ensureOnlineLocked() const {
    if (!info_.online) {
        throw LibraryError(
            LibraryErrorKind::Offline,
            "Library '" + info_.libraryId + "' is offline");
    }
}

void MockLibrary::ensureWritableLocked() const {
    ensureOnlineLocked();
    if (info_.readOnly) {
        throw LibraryError(
            LibraryErrorKind::ReadOnly,
            "Library '" + info_.libraryId + "' is read-only");
    }
}

MockLibrary::TransactionState& MockLibrary::requireTransactionLocked(const TransactionId& tx) {
    const auto it = transactions_.find(tx.value);
    if (it == transactions_.end()) {
        throw LibraryError(
            LibraryErrorKind::TransactionClosed,
            "Transaction is not active: " + tx.value);
    }
    return it->second;
}

MockLibrary::StagedDiscOp& MockLibrary::ensureStagedDiscLocked(
    TransactionState& st,
    std::string_view discUid) {
    const std::string key(discUid);
    if (const auto it = st.discOps.find(key); it != st.discOps.end()) {
        if (it->second.isDelete) {
            throw LibraryError(
                LibraryErrorKind::InvalidArgument,
                "Cannot modify disc staged for deletion: " + key);
        }
        return it->second;
    }

    const auto committed_it = discs_.find(key);
    if (committed_it == discs_.end()) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Disc not found: " + key);
    }

    StagedDiscOp op{};
    op.isCreate = false;
    op.observedMetaRevision = committed_it->second.record.metaRevision;
    op.observedArtworkRevision = committed_it->second.record.artworkRevision;
    op.record = committed_it->second.record;
    op.artworks = committed_it->second.artworks;
    op.files = committed_it->second.files;
    auto [inserted, ok] = st.discOps.emplace(key, std::move(op));
    (void)ok;
    return inserted->second;
}

void MockLibrary::checkDiscUniquenessLocked(
    const std::map<std::string, CommittedDisc>& committed,
    const std::string& candidateUid,
    const std::string& tocSignature,
    const std::string& edition,
    bool allowDuplicateToc,
    const std::string* ignoreUid) const {
    if (const auto it = committed.find(candidateUid);
        it != committed.end() && (ignoreUid == nullptr || it->first != *ignoreUid)) {
        throw LibraryError(
            LibraryErrorKind::AlreadyExists,
            "Disc already exists with DiscUid " + candidateUid,
            it->first);
    }

    const std::string norm_edition = normalize_edition(edition);
    if (allowDuplicateToc && norm_edition.empty()) {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "allowDuplicateToc requires a non-empty edition label");
    }

    for (const auto& [uid, entry] : committed) {
        if (ignoreUid != nullptr && uid == *ignoreUid) {
            continue;
        }
        if (entry.record.tocSignature != tocSignature) {
            continue;
        }
        if (!allowDuplicateToc) {
            throw LibraryError(
                LibraryErrorKind::AlreadyExists,
                "Disc with matching TOC already exists: " + uid,
                uid);
        }
        if (normalize_edition(entry.record.edition) == norm_edition) {
            throw LibraryError(
                LibraryErrorKind::AlreadyExists,
                "Disc edition '" + edition + "' with matching TOC already exists: " + uid,
                uid);
        }
    }
}

void MockLibrary::syncArtworkListLocked(
    DiscRecord& record,
    const std::map<ArtworkKey, StoredArtwork>& artMap) const {
    record.artworks.clear();
    record.artworks.reserve(artMap.size());
    for (const auto& [key, art] : artMap) {
        (void)key;
        record.artworks.push_back(art.descriptor);
    }
}

LibraryInfo MockLibrary::getLibraryInfo() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return info_;
}

std::pair<std::uint64_t, std::vector<DiscRevisionEntry>> MockLibrary::listDiscRevisions() const {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureOnlineLocked();
    std::vector<DiscRevisionEntry> revs;
    revs.reserve(discs_.size());
    for (const auto& [uid, entry] : discs_) {
        revs.push_back(DiscRevisionEntry{
            .discUid = uid,
            .metaRevision = entry.record.metaRevision,
            .artworkRevision = entry.record.artworkRevision,
        });
    }
    return {info_.catalogRevision, revs};
}

std::vector<DiscSummary> MockLibrary::listDiscs() const {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureOnlineLocked();
    std::vector<DiscSummary> out;
    out.reserve(discs_.size());
    for (const auto& [uid, entry] : discs_) {
        (void)uid;
        out.push_back(make_disc_summary(entry.record));
    }
    return out;
}

std::vector<DiscSummary> MockLibrary::findDiscsByToc(std::string_view tocSignature) const {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureOnlineLocked();
    std::vector<DiscSummary> out;
    for (const auto& [uid, entry] : discs_) {
        (void)uid;
        if (entry.record.tocSignature == tocSignature) {
            out.push_back(make_disc_summary(entry.record));
        }
    }
    return out;
}

DiscRecord MockLibrary::readDiscMeta(std::string_view discUid) const {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureOnlineLocked();
    const auto it = discs_.find(std::string(discUid));
    if (it == discs_.end()) {
        throw LibraryError(LibraryErrorKind::NotFound, "Disc not found: " + std::string(discUid));
    }
    return it->second.record;
}

std::vector<DiscRecord> MockLibrary::readDiscMetaBatch(
    std::span<const std::string> discUids) const {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureOnlineLocked();
    std::vector<DiscRecord> out;
    out.reserve(discUids.size());
    for (const auto& uid : discUids) {
        if (const auto it = discs_.find(uid); it != discs_.end()) {
            out.push_back(it->second.record);
        }
    }
    return out;
}

std::vector<ArtworkPayload> MockLibrary::readDiscImages(
    std::string_view discUid,
    const ArtworkQuery& query) const {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureOnlineLocked();
    const auto it = discs_.find(std::string(discUid));
    if (it == discs_.end()) {
        throw LibraryError(LibraryErrorKind::NotFound, "Disc not found: " + std::string(discUid));
    }

    std::vector<ArtworkPayload> results;
    for (const auto& [key, art] : it->second.artworks) {
        if (query.role.has_value() && key.role != *query.role) {
            continue;
        }
        if (query.index.has_value() && key.index != *query.index) {
            continue;
        }
        ArtworkPayload payload{};
        payload.descriptor = art.descriptor;
        payload.variant = query.variant;
        switch (query.variant) {
            case ArtworkVariant::Original:
                payload.data = art.original;
                break;
            case ArtworkVariant::ThumbnailSmall:
                payload.data = art.thumbSmall;
                break;
            case ArtworkVariant::ThumbnailMedium:
                payload.data = art.thumbMedium;
                break;
        }
        results.push_back(std::move(payload));
        if (query.maxCount > 0 && results.size() >= query.maxCount) {
            break;
        }
    }
    return results;
}

std::shared_ptr<ILibraryRandomAccessStream> MockLibrary::openDiscFileStream(
    std::string_view discUid,
    std::string_view logicalFilename) const {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureOnlineLocked();
    const auto it = discs_.find(std::string(discUid));
    if (it == discs_.end()) {
        throw LibraryError(LibraryErrorKind::NotFound, "Disc not found: " + std::string(discUid));
    }
    const auto file_it = it->second.files.find(std::string(logicalFilename));
    if (file_it == it->second.files.end()) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "File '" + std::string(logicalFilename) + "' not found on disc " + std::string(discUid));
    }
    return std::make_shared<MemoryRandomAccessStream>(std::string(logicalFilename), file_it->second);
}

std::unique_ptr<mycds::DiscSource> MockLibrary::openDiscSource(
    std::string_view discUid,
    std::string_view /*preferredFormatId*/) const {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureOnlineLocked();
    const auto it = discs_.find(std::string(discUid));
    if (it == discs_.end()) {
        throw LibraryError(LibraryErrorKind::NotFound, "Disc not found: " + std::string(discUid));
    }
    if (it->second.record.kind == DiscKind::MetadataOnly) {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "Disc " + std::string(discUid) + " is MetadataOnly and has no playable audio stream");
    }
    throw LibraryError(
        LibraryErrorKind::InvalidArgument,
        "MockLibrary does not provide audio DiscSource playback");
}

std::vector<PlaylistSummary> MockLibrary::listPlaylists() const {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureOnlineLocked();
    std::vector<PlaylistSummary> out;
    out.reserve(playlists_.size());
    for (const auto& [id, pl] : playlists_) {
        (void)id;
        out.push_back(pl.summary);
    }
    return out;
}

Playlist MockLibrary::readPlaylist(std::string_view playlistId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureOnlineLocked();
    const auto it = playlists_.find(std::string(playlistId));
    if (it == playlists_.end()) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Playlist not found: " + std::string(playlistId));
    }
    return it->second;
}

TransactionId MockLibrary::beginTransaction() {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritableLocked();
    const std::string tx_id = "mock-tx-" + std::to_string(++nextTxCounter_);
    TransactionState st{};
    st.baseCatalogRevision = info_.catalogRevision;
    transactions_.emplace(tx_id, std::move(st));
    return TransactionId{tx_id, info_.catalogRevision};
}

std::string MockLibrary::createDisc(
    const TransactionId& tx,
    const DiscCreateParams& params) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritableLocked();
    TransactionState& st = requireTransactionLocked(tx);

    if (params.tracks.empty()) {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "Cannot create disc with zero tracks");
    }

    const std::string toc_sig = compute_toc_signature(
        params.kind,
        params.discInfo,
        params.tracks,
        params.metadata.discMetadata,
        params.metadata.trackMetadata);
    const std::string uid = compute_disc_uid(toc_sig, params.metadata.edition);

    // Pre-flight check against committed catalog.
    checkDiscUniquenessLocked(discs_, uid, toc_sig, params.metadata.edition, params.allowDuplicateToc);

    // Also guard against duplicates staged within the same transaction.
    if (st.discOps.find(uid) != st.discOps.end() && !st.discOps[uid].isDelete) {
        throw LibraryError(
            LibraryErrorKind::AlreadyExists,
            "Disc already staged in this transaction: " + uid,
            uid);
    }
    for (const auto& [staged_uid, staged_op] : st.discOps) {
        if (staged_op.isDelete) continue;
        if (staged_op.record.tocSignature == toc_sig) {
            if (!params.allowDuplicateToc ||
                normalize_edition(staged_op.record.edition) == normalize_edition(params.metadata.edition)) {
                throw LibraryError(
                    LibraryErrorKind::AlreadyExists,
                    "Disc with matching TOC already staged in this transaction: " + staged_uid,
                    staged_uid);
            }
        }
    }

    const std::string now = current_utc_iso8601();
    DiscRecord rec{};
    rec.discUid = uid;
    rec.metaRevision = 1;
    rec.artworkRevision = 1;
    rec.kind = params.kind;
    rec.edition = params.metadata.edition;
    rec.addedAtIso = now;
    rec.updatedAtIso = now;
    rec.tocSignature = toc_sig;
    rec.discInfo = params.discInfo;
    rec.tracks = params.tracks;
    rec.discMetadata = params.metadata.discMetadata;
    rec.trackMetadata = params.metadata.trackMetadata;
    rec.editorialArticles = params.metadata.editorialArticles;

    StagedDiscOp op{};
    op.isCreate = true;
    op.allowDuplicateToc = params.allowDuplicateToc;
    op.metaDirty = true;
    op.record = std::move(rec);
    st.discOps[uid] = std::move(op);
    return uid;
}

void MockLibrary::writeDiscDataFile(
    const TransactionId& tx,
    std::string_view discUid,
    std::string_view logicalFilename,
    ILibraryRandomAccessStream& sourceStream) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritableLocked();
    TransactionState& st = requireTransactionLocked(tx);
    StagedDiscOp& op = ensureStagedDiscLocked(st, discUid);
    op.files[std::string(logicalFilename)] = read_entire_stream(sourceStream);
    op.metaDirty = true;
}

void MockLibrary::registerDiscDataFormat(
    const TransactionId& tx,
    std::string_view discUid,
    const DiscDataFormat& format) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritableLocked();
    TransactionState& st = requireTransactionLocked(tx);
    StagedDiscOp& op = ensureStagedDiscLocked(st, discUid);

    auto it = std::find_if(op.record.formats.begin(), op.record.formats.end(),
                           [&](const DiscDataFormat& f) { return f.formatId == format.formatId; });
    if (it != op.record.formats.end()) {
        *it = format;
    } else {
        op.record.formats.push_back(format);
    }
    op.metaDirty = true;
}

void MockLibrary::writeDiscMeta(
    const TransactionId& tx,
    std::string_view discUid,
    const DiscMetadataUpdate& metadata) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritableLocked();
    TransactionState& st = requireTransactionLocked(tx);
    StagedDiscOp& op = ensureStagedDiscLocked(st, discUid);

    op.record.discMetadata = metadata.discMetadata;
    op.record.trackMetadata = metadata.trackMetadata;
    op.record.edition = metadata.edition;
    op.record.editorialArticles = metadata.editorialArticles;
    op.record.updatedAtIso = current_utc_iso8601();
    op.metaDirty = true;
}

ArtworkDescriptor MockLibrary::putDiscImage(
    const TransactionId& tx,
    std::string_view discUid,
    const ArtworkWriteRequest& request) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritableLocked();
    TransactionState& st = requireTransactionLocked(tx);
    StagedDiscOp& op = ensureStagedDiscLocked(st, discUid);

    if (request.data.empty()) {
        throw LibraryError(LibraryErrorKind::InvalidArgument, "Artwork payload cannot be empty");
    }

    ArtworkDescriptor desc{};
    desc.role = request.role;
    desc.index = request.index;
    desc.label = request.label;
    desc.subtitle = request.subtitle;
    desc.mimeType = request.mimeType.empty() ? "image/jpeg" : request.mimeType;
    desc.byteSize = static_cast<std::uint64_t>(request.data.size());
    desc.sha256 = sha256_hex(request.data);

    StoredArtwork stored{};
    stored.descriptor = desc;
    stored.original.assign(request.data.begin(), request.data.end());
    stored.thumbSmall = stored.original;
    stored.thumbMedium = stored.original;

    op.artworks[ArtworkKey{request.role, request.index}] = std::move(stored);
    syncArtworkListLocked(op.record, op.artworks);
    op.record.updatedAtIso = current_utc_iso8601();
    op.artworkDirty = true;
    return desc;
}

void MockLibrary::removeDiscImage(
    const TransactionId& tx,
    std::string_view discUid,
    ArtworkRole role,
    std::uint32_t index) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritableLocked();
    TransactionState& st = requireTransactionLocked(tx);
    StagedDiscOp& op = ensureStagedDiscLocked(st, discUid);

    const auto erased = op.artworks.erase(ArtworkKey{role, index});
    if (erased == 0) {
        throw LibraryError(LibraryErrorKind::NotFound, "Artwork slot not found on disc " + std::string(discUid));
    }
    syncArtworkListLocked(op.record, op.artworks);
    op.record.updatedAtIso = current_utc_iso8601();
    op.artworkDirty = true;
}

void MockLibrary::deleteDisc(
    const TransactionId& tx,
    std::string_view discUid) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritableLocked();
    TransactionState& st = requireTransactionLocked(tx);
    const std::string key(discUid);

    if (const auto staged_it = st.discOps.find(key); staged_it != st.discOps.end() && staged_it->second.isCreate) {
        st.discOps.erase(staged_it);
        return;
    }

    const auto committed_it = discs_.find(key);
    if (committed_it == discs_.end()) {
        throw LibraryError(LibraryErrorKind::NotFound, "Disc not found: " + key);
    }

    StagedDiscOp op{};
    op.isDelete = true;
    op.observedMetaRevision = committed_it->second.record.metaRevision;
    op.observedArtworkRevision = committed_it->second.record.artworkRevision;
    st.discOps[key] = std::move(op);
}

std::string MockLibrary::putPlaylist(
    const TransactionId& tx,
    const Playlist& playlist) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritableLocked();
    TransactionState& st = requireTransactionLocked(tx);

    Playlist copy = playlist;
    if (copy.summary.playlistId.empty()) {
        copy.summary.playlistId = make_synthetic_playlist_uuid(++nextPlaylistCounter_);
    }
    copy.summary.itemCount = copy.items.size();
    int total_sec = 0;
    for (const auto& item : copy.items) {
        total_sec += std::max(0, item.cachedDurationSeconds);
    }
    copy.summary.totalDurationSeconds = total_sec;
    copy.summary.updatedAtIso = current_utc_iso8601();

    StagedPlaylistOp op{};
    op.isDelete = false;
    if (const auto existing_staged = st.playlistOps.find(copy.summary.playlistId);
        existing_staged != st.playlistOps.end()) {
        op.existedAtBase = existing_staged->second.existedAtBase;
        op.observedRevision = existing_staged->second.observedRevision;
    } else if (const auto committed_it = playlists_.find(copy.summary.playlistId);
               committed_it != playlists_.end()) {
        op.existedAtBase = true;
        op.observedRevision = committed_it->second.summary.revision;
    }
    op.playlist = std::move(copy);
    const std::string id = op.playlist.summary.playlistId;
    st.playlistOps[id] = std::move(op);
    return id;
}

void MockLibrary::deletePlaylist(
    const TransactionId& tx,
    std::string_view playlistId) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritableLocked();
    TransactionState& st = requireTransactionLocked(tx);
    const std::string key(playlistId);

    const auto committed_it = playlists_.find(key);
    if (committed_it == playlists_.end()) {
        if (st.playlistOps.erase(key) > 0) {
            return;
        }
        throw LibraryError(LibraryErrorKind::NotFound, "Playlist not found: " + key);
    }

    StagedPlaylistOp op{};
    op.isDelete = true;
    op.existedAtBase = true;
    op.observedRevision = committed_it->second.summary.revision;
    st.playlistOps[key] = std::move(op);
}

std::uint64_t MockLibrary::commitTransaction(const TransactionId& tx) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritableLocked();
    const auto tx_it = transactions_.find(tx.value);
    if (tx_it == transactions_.end()) {
        throw LibraryError(
            LibraryErrorKind::TransactionClosed,
            "Transaction is not active: " + tx.value);
    }
    TransactionState st = std::move(tx_it->second);
    transactions_.erase(tx_it);

    // 1. Validate completeness, atomic deduplication, and optimistic concurrency conflicts.
    for (const auto& [uid, op] : st.discOps) {
        if (op.isCreate) {
            if (op.record.kind == DiscKind::Cdda && op.record.formats.empty()) {
                throw LibraryError(
                    LibraryErrorKind::InvalidArgument,
                    "CDDA disc must register at least one DiscDataFormat before commit: " + uid);
            }
            checkDiscUniquenessLocked(
                discs_,
                uid,
                op.record.tocSignature,
                op.record.edition,
                op.allowDuplicateToc);
        } else {
            const auto cur = discs_.find(uid);
            if (cur == discs_.end()) {
                throw LibraryError(
                    LibraryErrorKind::TransactionConflict,
                    "Disc was deleted by a concurrent transaction: " + uid,
                    uid);
            }
            if (cur->second.record.metaRevision != op.observedMetaRevision ||
                cur->second.record.artworkRevision != op.observedArtworkRevision) {
                throw LibraryError(
                    LibraryErrorKind::TransactionConflict,
                    "Disc was modified by a concurrent transaction: " + uid,
                    uid);
            }
        }
    }

    for (const auto& [id, op] : st.playlistOps) {
        const auto cur = playlists_.find(id);
        if (op.existedAtBase) {
            if (cur == playlists_.end() || cur->second.summary.revision != op.observedRevision) {
                throw LibraryError(
                    LibraryErrorKind::TransactionConflict,
                    "Playlist was modified or deleted concurrently: " + id,
                    id);
            }
        } else if (!op.isDelete && cur != playlists_.end()) {
            throw LibraryError(
                LibraryErrorKind::TransactionConflict,
                "Playlist was created concurrently: " + id,
                id);
        }
    }

    // 2. Apply all staged mutations atomically while holding mutex_.
    for (auto& [uid, op] : st.discOps) {
        if (op.isDelete) {
            discs_.erase(uid);
            continue;
        }
        CommittedDisc committed{};
        committed.record = std::move(op.record);
        if (!op.isCreate) {
            if (op.metaDirty) {
                committed.record.metaRevision = op.observedMetaRevision + 1;
            }
            if (op.artworkDirty) {
                committed.record.artworkRevision = op.observedArtworkRevision + 1;
            }
        }
        committed.artworks = std::move(op.artworks);
        committed.files = std::move(op.files);
        discs_[uid] = std::move(committed);
    }

    for (auto& [id, op] : st.playlistOps) {
        if (op.isDelete) {
            playlists_.erase(id);
            continue;
        }
        op.playlist.summary.revision = op.existedAtBase ? (op.observedRevision + 1) : 1;
        playlists_[id] = std::move(op.playlist);
    }

    ++info_.catalogRevision;
    return info_.catalogRevision;
}

void MockLibrary::abortTransaction(const TransactionId& tx) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    transactions_.erase(tx.value);
}

std::shared_ptr<MockLibrary> create_default_mock_library(
    std::string library_id,
    std::string display_name) {
    auto lib = std::make_shared<MockLibrary>(
        std::move(library_id),
        std::move(display_name));

    struct FixtureAlbum {
        DiscCreateParams params;
        const char* added_iso;
    };

    std::vector<FixtureAlbum> albums;
    albums.push_back({
        make_fixture_params(
            "Pink Floyd", "The Dark Side of the Moon", 1973, "Progressive Rock",
            {
                {1, 222, "Speak to Me / Breathe"},
                {2, 255, "On the Run"},
                {3, 178, "Time"},
                {4, 321, "The Great Gig in the Sky"},
                {5, 192, "Money"},
                {6, 288, "Us and Them"},
                {7, 364, "Any Colour You Like"},
                {8, 213, "Brain Damage"},
                {9, 260, "Eclipse"}
            },
            {
                {
                    "Wikipedia",
                    "",
                    "en",
                    "The Dark Side of the Moon is the eighth studio album by the English rock band Pink Floyd, "
                    "released on 1 March 1973 by Harvest Records. Developed during live performances before recording "
                    "began, it was conceived as a concept album focusing on the pressures faced by the band and "
                    "modern life, featuring multitrack tape loops, analog synthesizers, and seamless transitions."
                },
                {
                    "Music Magazines",
                    "",
                    "en",
                    "Rolling Stone & Classic Rock Retrospective:\n\n"
                    "Engineered by Alan Parsons at Abbey Road Studios, the album set a benchmark for studio "
                    "production and hi-fi demonstration discs. Its continuous suite structure rewards uninterrupted "
                    "CD playback from 'Speak to Me' through the final heartbeat of 'Eclipse'."
                },
                {
                    "Liner Notes",
                    "",
                    "en",
                    "Recorded at Abbey Road Studios, London between June 1972 and January 1973.\n"
                    "Produced by Pink Floyd. Engineered by Alan Parsons.\n"
                    "Sleeve design by Hipgnosis and George Hardie."
                }
            }),
        "2026-10-12T00:00:00Z"
    });

    albums.push_back({
        make_fixture_params(
            "The Beatles", "Abbey Road", 1969, "Rock",
            {
                {1, 260, "Come Together"},
                {2, 182, "Something"},
                {3, 207, "Maxwell's Silver Hammer"},
                {4, 196, "Oh! Darling"},
                {5, 171, "Octopus's Garden"},
                {6, 467, "I Want You (She's So Heavy)"},
                {7, 185, "Here Comes the Sun"},
                {8, 165, "Because"},
                {9, 243, "You Never Give Me Your Money"}
            },
            {
                {
                    "Wikipedia",
                    "",
                    "en",
                    "Abbey Road is the eleventh studio album by the English rock band the Beatles, released on "
                    "26 September 1969. It was the last album the band recorded together, notable for its "
                    "symphonic Side Two medley and George Martin's orchestral arrangements."
                },
                {
                    "Music Magazines",
                    "",
                    "en",
                    "Mojo / Sound On Sound Feature:\n\n"
                    "Recorded on a solid-state EMI TG12345 console, Abbey Road marked a dramatic shift toward "
                    "richer, warmer stereo imaging and prominent Moog synthesizer textures."
                },
                {
                    "Liner Notes",
                    "",
                    "en",
                    "Produced by George Martin. Recorded at EMI Studios, Abbey Road, London (1969)."
                }
            }),
        "2026-11-01T00:00:00Z"
    });

    albums.push_back({
        make_fixture_params(
            "Miles Davis", "Kind of Blue", 1959, "Jazz",
            {
                {1, 562, "So What"},
                {2, 584, "Freddie Freeloader"},
                {3, 592, "Blue in Green"},
                {4, 693, "All Blues"},
                {5, 565, "Flamenco Sketches"}
            }),
        "2026-10-25T00:00:00Z"
    });

    albums.push_back({
        make_fixture_params(
            "Daft Punk", "Random Access Memories", 2013, "Electronic",
            {
                {1, 274, "Give Life Back to Music"},
                {2, 321, "The Game of Love"},
                {3, 544, "Giorgio by Moroder"},
                {4, 228, "Within"},
                {5, 335, "Instant Crush"},
                {6, 353, "Lose Yourself to Dance"},
                {7, 405, "Touch"},
                {8, 368, "Get Lucky"}
            }),
        "2026-11-10T00:00:00Z"
    });

    albums.push_back({
        make_fixture_params(
            "Pink Floyd", "Wish You Were Here", 1975, "Progressive Rock",
            {
                {1, 810, "Shine On You Crazy Diamond (Parts I-V)"},
                {2, 452, "Welcome to the Machine"},
                {3, 308, "Have a Cigar"},
                {4, 340, "Wish You Were Here"},
                {5, 748, "Shine On You Crazy Diamond (Parts VI-IX)"}
            }),
        "2026-09-18T00:00:00Z"
    });

    albums.push_back({
        make_fixture_params(
            "Fleetwood Mac", "Rumours", 1977, "Rock",
            {
                {1, 165, "Second Hand News"},
                {2, 257, "Dreams"},
                {3, 134, "Never Going Back Again"},
                {4, 208, "Don't Stop"},
                {5, 223, "Go Your Own Way"},
                {6, 200, "Songbird"},
                {7, 270, "The Chain"}
            }),
        "2026-11-14T00:00:00Z"
    });

    albums.push_back({
        make_fixture_params(
            "Мумий Тролль", "Морская", 1997, "Russian Rock",
            {
                {1, 157, "Вдруг ушли поезда"},
                {2, 139, "Девочка"},
                {3, 159, "Владивосток 2000"},
                {4, 140, "Утекай"},
                {5, 177, "Кот кота"},
                {6, 226, "Морская болезнь"},
                {7, 231, "Новая луна апреля"},
                {8, 183, "Роза Люксембург"},
                {9, 179, "Забавы"},
                {10, 191, "Скорость"},
                {11, 238, "Инопланетный гость"},
                {12, 173, "Странные игры"},
                {13, 231, "Сиамские сердца"},
                {14, 142, "Время года"}
            }),
        "2026-12-19T00:00:00Z"
    });

    const TransactionId tx = lib->beginTransaction();
    std::vector<std::pair<std::string, const char*>> added_dates;
    std::string dsotm_uid;
    std::string abbey_uid;
    for (const auto& album : albums) {
        const std::string uid = lib->createDisc(tx, album.params);
        attach_default_artwork_slots(*lib, tx, uid, album.params.metadata.discMetadata.title);
        added_dates.emplace_back(uid, album.added_iso);
        if (album.params.metadata.discMetadata.title == "The Dark Side of the Moon") {
            dsotm_uid = uid;
        } else if (album.params.metadata.discMetadata.title == "Abbey Road") {
            abbey_uid = uid;
        }
    }

    Playlist sample_playlist{};
    sample_playlist.summary.name = "Classic Favorites";
    sample_playlist.summary.description = "Curated sample tracks across mock discs";
    sample_playlist.items = {
        {dsotm_uid, 3, "Time", "Pink Floyd", "The Dark Side of the Moon", 178},
        {dsotm_uid, 5, "Money", "Pink Floyd", "The Dark Side of the Moon", 192},
        {abbey_uid, 7, "Here Comes the Sun", "The Beatles", "Abbey Road", 185},
    };
    (void)lib->putPlaylist(tx, sample_playlist);

    (void)lib->commitTransaction(tx);

    for (const auto& [uid, iso] : added_dates) {
        lib->setDiscAddedAtIsoForFixture(uid, iso);
    }

    return lib;
}

} // namespace mycds::library
