#include "library/disc_identity.hpp"
#include "library/library.hpp"
#include "library/library_error.hpp"
#include "library/library_json.hpp"
#include "library/library_metadata_cache.hpp"
#include "library/library_types.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <unistd.h>
#include <vector>

#include <gtest/gtest.h>

namespace mycds::library {
namespace {

namespace fs = std::filesystem;

class ScopedTempDir {
public:
    explicit ScopedTempDir(const std::string& label) {
        const fs::path base = fs::temp_directory_path();
        path_ = base / ("mycds_lib_p1_" + label + "_" + std::to_string(static_cast<long>(::getpid())) +
                        "_" + std::to_string(++counter_));
        fs::remove_all(path_);
        fs::create_directories(path_);
    }

    ~ScopedTempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }

    ScopedTempDir(const ScopedTempDir&) = delete;
    ScopedTempDir& operator=(const ScopedTempDir&) = delete;

    [[nodiscard]] const fs::path& path() const noexcept { return path_; }

private:
    static inline int counter_ = 0;
    fs::path path_{};
};

DiscRecord make_sample_disc(
    const std::string& title,
    const std::string& performer,
    std::int64_t end_lba,
    const std::vector<std::int64_t>& track_starts,
    const std::string& edition = {},
    std::uint64_t meta_rev = 1,
    std::uint64_t art_rev = 1) {
    DiscRecord rec{};
    rec.kind = DiscKind::Cdda;
    rec.edition = edition;
    rec.metaRevision = meta_rev;
    rec.artworkRevision = art_rev;
    rec.addedAtIso = "2026-12-22T10:00:00Z";
    rec.updatedAtIso = "2026-12-22T10:00:00Z";
    rec.discInfo = mycds::DiscInfo{
        .firstTrack = 1,
        .lastTrack = static_cast<int>(track_starts.size()),
        .startLba = 0,
        .endLba = end_lba,
        .sessions = 1,
        .rawStartSector = 0,
        .rawEndSector = end_lba,
    };
    for (std::size_t i = 0; i < track_starts.size(); ++i) {
        const std::int64_t start = track_starts[i];
        const std::int64_t end = (i + 1U < track_starts.size()) ? track_starts[i + 1U] : end_lba;
        rec.tracks.push_back(mycds::TrackInfo{
            .number = static_cast<int>(i + 1U),
            .type = mycds::TrackType::Audio,
            .startLba = start,
            .endLba = end,
            .index01Lba = start,
            .indexes = {mycds::IndexInfo{
                .trackNumber = static_cast<int>(i + 1U),
                .number = 1,
                .lba = start,
                .explicitFromSource = true,
            }},
        });
        rec.trackMetadata.push_back(mycds::TrackMetadata{
            .trackNumber = static_cast<int>(i + 1U),
            .title = "Track " + std::to_string(i + 1U),
        });
    }
    rec.discMetadata.title = title;
    rec.discMetadata.performer = performer;
    rec.discMetadata.genre = "Rock";
    rec.discMetadata.releaseYear = 1997;
    rec.tocSignature = compute_toc_signature(rec.discInfo, rec.tracks);
    rec.discUid = compute_disc_uid(rec.tocSignature, rec.edition);
    return rec;
}

/// Minimal read-only test fake implementing ILibrary for cache sync tests.
class FakeSyncLibrary final : public ILibrary {
public:
    LibraryInfo info{
        .libraryId = "11111111-2222-4333-8444-555555555555",
        .displayName = "Test Remote Library",
        .type = LibraryType::Mock,
        .readOnly = true,
        .online = true,
        .catalogRevision = 1,
        .uriOrPath = "mock://test",
    };
    std::map<std::string, DiscRecord> discs{};
    std::vector<PlaylistSummary> playlists{};
    bool throwOffline{false};

    mutable int listRevisionsCalls{0};
    mutable int batchReadCalls{0};
    mutable std::vector<std::size_t> batchSizes{};
    mutable std::vector<std::string> requestedUids{};

    LibraryInfo getLibraryInfo() const override {
        if (throwOffline) {
            throw LibraryError(LibraryErrorKind::Offline, "Simulated network outage");
        }
        auto copy = info;
        copy.catalogRevision = info.catalogRevision;
        return copy;
    }

    std::pair<std::uint64_t, std::vector<DiscRevisionEntry>> listDiscRevisions() const override {
        ++listRevisionsCalls;
        if (throwOffline || !info.online) {
            throw LibraryError(LibraryErrorKind::Offline, "Simulated network outage");
        }
        std::vector<DiscRevisionEntry> revs;
        revs.reserve(discs.size());
        for (const auto& [uid, rec] : discs) {
            revs.push_back(DiscRevisionEntry{uid, rec.metaRevision, rec.artworkRevision});
        }
        return {info.catalogRevision, revs};
    }

    std::vector<DiscSummary> listDiscs() const override {
        std::vector<DiscSummary> out;
        for (const auto& [uid, rec] : discs) {
            (void)uid;
            out.push_back(make_disc_summary(rec));
        }
        return out;
    }

    std::vector<DiscSummary> findDiscsByToc(std::string_view tocSignature) const override {
        std::vector<DiscSummary> out;
        for (const auto& [uid, rec] : discs) {
            (void)uid;
            if (rec.tocSignature == tocSignature) {
                out.push_back(make_disc_summary(rec));
            }
        }
        return out;
    }

    DiscRecord readDiscMeta(std::string_view discUid) const override {
        const auto it = discs.find(std::string(discUid));
        if (it == discs.end()) {
            throw LibraryError(LibraryErrorKind::NotFound, "Missing disc");
        }
        return it->second;
    }

    std::vector<DiscRecord> readDiscMetaBatch(
        std::span<const std::string> discUids) const override {
        ++batchReadCalls;
        batchSizes.push_back(discUids.size());
        std::vector<DiscRecord> out;
        out.reserve(discUids.size());
        for (const auto& uid : discUids) {
            requestedUids.push_back(uid);
            if (const auto it = discs.find(uid); it != discs.end()) {
                out.push_back(it->second);
            }
        }
        return out;
    }

    std::vector<ArtworkPayload> readDiscImages(
        std::string_view, const ArtworkQuery&) const override {
        return {};
    }

    std::shared_ptr<ILibraryRandomAccessStream> openDiscFileStream(
        std::string_view, std::string_view) const override {
        throw LibraryError(LibraryErrorKind::NotFound, "Not implemented in fake");
    }

    std::unique_ptr<mycds::DiscSource> openDiscSource(
        std::string_view, std::string_view) const override {
        throw LibraryError(LibraryErrorKind::InvalidArgument, "MetadataOnly fake");
    }

    std::vector<PlaylistSummary> listPlaylists() const override {
        return playlists;
    }

    Playlist readPlaylist(std::string_view) const override {
        throw LibraryError(LibraryErrorKind::NotFound, "Not implemented in fake");
    }

    TransactionId beginTransaction() override {
        throw LibraryError(LibraryErrorKind::ReadOnly, "Read-only fake");
    }
    std::string createDisc(const TransactionId&, const DiscCreateParams&) override {
        throw LibraryError(LibraryErrorKind::ReadOnly, "Read-only fake");
    }
    void writeDiscDataFile(const TransactionId&, std::string_view, std::string_view,
                           ILibraryRandomAccessStream&) override {
        throw LibraryError(LibraryErrorKind::ReadOnly, "Read-only fake");
    }
    void registerDiscDataFormat(const TransactionId&, std::string_view,
                                const DiscDataFormat&) override {
        throw LibraryError(LibraryErrorKind::ReadOnly, "Read-only fake");
    }
    void writeDiscMeta(const TransactionId&, std::string_view,
                       const DiscMetadataUpdate&) override {
        throw LibraryError(LibraryErrorKind::ReadOnly, "Read-only fake");
    }
    ArtworkDescriptor putDiscImage(const TransactionId&, std::string_view,
                                   const ArtworkWriteRequest&) override {
        throw LibraryError(LibraryErrorKind::ReadOnly, "Read-only fake");
    }
    void removeDiscImage(const TransactionId&, std::string_view,
                         ArtworkRole, std::uint32_t) override {
        throw LibraryError(LibraryErrorKind::ReadOnly, "Read-only fake");
    }
    void deleteDisc(const TransactionId&, std::string_view) override {
        throw LibraryError(LibraryErrorKind::ReadOnly, "Read-only fake");
    }
    std::string putPlaylist(const TransactionId&, const Playlist&) override {
        throw LibraryError(LibraryErrorKind::ReadOnly, "Read-only fake");
    }
    void deletePlaylist(const TransactionId&, std::string_view) override {
        throw LibraryError(LibraryErrorKind::ReadOnly, "Read-only fake");
    }
    std::uint64_t commitTransaction(const TransactionId&) override {
        throw LibraryError(LibraryErrorKind::ReadOnly, "Read-only fake");
    }
    void abortTransaction(const TransactionId&) noexcept override {}
};

// -----------------------------------------------------------------------------
// Hashing, UUIDv5 & Deterministic Disc Identity Tests
// -----------------------------------------------------------------------------

TEST(DiscIdentityTest, Sha256KnownVectors) {
    EXPECT_EQ(
        sha256_hex(""),
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(
        sha256_hex("abc"),
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST(DiscIdentityTest, UuidV5MatchesRfc9562Vector) {
    // RFC 4122 / 9562 DNS namespace + "www.example.com"
    const std::string dns_ns = "6ba7b810-9dad-11d1-80b4-00c04fd430c8";
    const std::string id = uuid_v5(dns_ns, "www.example.com");
    EXPECT_EQ(id, "2ed6657d-e927-568b-95e1-2665a8aea6a2");
    EXPECT_TRUE(is_valid_uuid(id));
    EXPECT_EQ(id[14], '5');
    EXPECT_TRUE(id[19] == '8' || id[19] == '9' || id[19] == 'a' || id[19] == 'b');
    EXPECT_THROW(
        (void)uuid_v5("not-a-valid-uuid", "name"),
        LibraryError);
}

TEST(DiscIdentityTest, NormalizeEditionTrimsCollapsesAndCaseFoldsUtf8) {
    EXPECT_EQ(normalize_edition("  2011   Remaster\t "), "2011 remaster");
    EXPECT_EQ(normalize_edition("ЯПОНСКОЕ  ИЗДАНИЕ"), "японское издание");
    EXPECT_EQ(normalize_edition("Édition\xC2\xA0Spéciale"), "édition spéciale");
    EXPECT_EQ(normalize_edition("   "), "");
}

TEST(DiscIdentityTest, DeterministicDiscUidEquivalentAcrossRepresentations) {
    // Simulate importing the same CD twice: once from .toc/.bin with empty metadata,
    // once from .cue/.flac with populated CDDB metadata and reversed track vector order.
    const mycds::DiscInfo info{
        .firstTrack = 1,
        .lastTrack = 3,
        .startLba = 0,
        .endLba = 60000,
    };
    const std::vector<mycds::TrackInfo> toc_tracks = {
        {.number = 1, .type = mycds::TrackType::Audio, .startLba = 0, .endLba = 20000, .index01Lba = 0},
        {.number = 2, .type = mycds::TrackType::Audio, .startLba = 19950, .endLba = 40000, .index01Lba = 20000},
        {.number = 3, .type = mycds::TrackType::Audio, .startLba = 40000, .endLba = 60000, .index01Lba = 40000},
    };
    const std::vector<mycds::TrackInfo> cue_tracks_reversed = {
        {.number = 3, .type = mycds::TrackType::Audio, .startLba = 40000, .endLba = 60000, .index01Lba = 40000},
        {.number = 2, .type = mycds::TrackType::Audio, .startLba = 20000, .endLba = 40000, .index01Lba = 20000},
        {.number = 1, .type = mycds::TrackType::Audio, .startLba = 0, .endLba = 20000, .index01Lba = 0},
    };

    const std::string sig_toc = compute_toc_signature(info, toc_tracks);
    const std::string sig_cue = compute_toc_signature(info, cue_tracks_reversed);
    EXPECT_EQ(sig_toc, sig_cue);
    EXPECT_EQ(sig_toc.size(), 64U);

    const std::string uid_default_1 = compute_disc_uid(sig_toc);
    const std::string uid_default_2 = compute_disc_uid(sig_cue, "   ");
    EXPECT_EQ(uid_default_1, uid_default_2);
    EXPECT_TRUE(is_valid_uuid(uid_default_1));

    // Intentional second edition produces a distinct deterministic DiscUid.
    const std::string uid_jp_1 = compute_disc_uid(sig_toc, "1985 Japan Pressing");
    const std::string uid_jp_2 = compute_disc_uid(sig_cue, "  1985  japan pressing ");
    EXPECT_NE(uid_jp_1, uid_default_1);
    EXPECT_EQ(uid_jp_1, uid_jp_2);

    // Changing lead-out or track type changes tocSignature and DiscUid.
    mycds::DiscInfo info_diff = info;
    info_diff.endLba = 60001;
    EXPECT_NE(compute_toc_signature(info_diff, toc_tracks), sig_toc);

    auto tracks_data = cue_tracks_reversed;
    tracks_data[0].type = mycds::TrackType::Data;
    EXPECT_NE(compute_toc_signature(info, tracks_data), sig_toc);
}

TEST(DiscIdentityTest, MetadataOnlySignatureIsDeterministic) {
    DiscCreateParams a{};
    a.kind = DiscKind::MetadataOnly;
    a.tracks = {
        {.number = 1, .type = mycds::TrackType::Audio, .startLba = 0, .endLba = 7500, .index01Lba = 0},
        {.number = 2, .type = mycds::TrackType::Audio, .startLba = 7500, .endLba = 15000, .index01Lba = 7500},
    };
    a.metadata.discMetadata.performer = "Мумий Тролль";
    a.metadata.discMetadata.title = "Морская";
    a.metadata.trackMetadata = {
        {.trackNumber = 1, .title = "Вдруг ушли поезда"},
        {.trackNumber = 2, .title = "Девочка"},
    };

    DiscCreateParams b = a;
    b.metadata.discMetadata.performer = "  мумий   тролль ";
    b.metadata.discMetadata.title = "морская";
    EXPECT_EQ(compute_disc_uid(a), compute_disc_uid(b));
}

TEST(LibraryErrorTest, PreservesKindAndConflictingEntityId) {
    LibraryError err(
        LibraryErrorKind::AlreadyExists,
        "Disc already in library",
        "d4f8a910-5c1e-4b8e-9a31-2f1c7e804b12");
    EXPECT_EQ(err.kind(), LibraryErrorKind::AlreadyExists);
    EXPECT_EQ(err.conflictingEntityId(), "d4f8a910-5c1e-4b8e-9a31-2f1c7e804b12");
}

// -----------------------------------------------------------------------------
// Exact-Integer JSON & Serialization Tests
// -----------------------------------------------------------------------------

TEST(LibraryJsonTest, PreservesLargeUint64AndNegativeInt64AndSurrogates) {
    const std::uint64_t large_u64 = 18000000000000000123ULL;
    const std::int64_t neg_i64 = -150;
    const std::string json_text =
        "{\"big\":" + std::to_string(large_u64) +
        ",\"neg\":" + std::to_string(neg_i64) +
        ",\"emoji\":\"\\uD83D\\uDCBF\"}";

    std::string err;
    const auto parsed = parse_json(json_text, &err);
    ASSERT_TRUE(parsed.has_value()) << err;
    EXPECT_EQ(parsed->get_uint("big"), large_u64);
    EXPECT_EQ(parsed->get_int("neg"), neg_i64);
    EXPECT_EQ(parsed->get_string("emoji"), "\xF0\x9F\x92\xBF");
}

TEST(LibraryJsonTest, DiscRecordRoundTrip) {
    DiscRecord orig = make_sample_disc("OK Computer", "Radiohead", 240688, {0, 21330, 50093});
    orig.discMetadata.databaseDiscId = "a60c890c";
    orig.discMetadata.userCorrected = true;
    orig.tracks[1].pregapStartLba = 21300;
    orig.tracks[1].pregapLength = 30;
    orig.formats.push_back(DiscDataFormat{
        .formatId = "cue+flac",
        .descriptor = DescriptorFormat::Cue,
        .encoding = AudioEncoding::Flac,
        .descriptorFilename = "disc.cue",
        .dataFiles = {"disc.flac"},
        .totalBytes = 345678901ULL,
        .lossless = true,
    });
    orig.artworks.push_back(ArtworkDescriptor{
        .role = ArtworkRole::FrontCover,
        .index = 0,
        .label = "Front Cover",
        .mimeType = "image/jpeg",
        .width = 1200,
        .height = 1200,
        .byteSize = 204800,
        .sha256 = sha256_hex("img"),
    });
    orig.editorialArticles.push_back(EditorialArticle{
        .sourceName = "Wikipedia",
        .sourceUrl = "https://en.wikipedia.org/wiki/OK_Computer",
        .language = "en",
        .text = "Third studio album by Radiohead.",
    });

    const std::string text = serialize_json(to_json(orig));
    const auto parsed = parse_json(text);
    ASSERT_TRUE(parsed.has_value());
    const DiscRecord round_trip = disc_record_from_json(*parsed);

    EXPECT_EQ(round_trip.discUid, orig.discUid);
    EXPECT_EQ(round_trip.tocSignature, orig.tocSignature);
    EXPECT_EQ(round_trip.discInfo.endLba, orig.discInfo.endLba);
    ASSERT_EQ(round_trip.tracks.size(), 3U);
    EXPECT_EQ(round_trip.tracks[1].pregapStartLba, 21300);
    EXPECT_EQ(round_trip.tracks[1].pregapLength, 30);
    EXPECT_EQ(round_trip.discMetadata.databaseDiscId, "a60c890c");
    EXPECT_TRUE(round_trip.discMetadata.userCorrected);
    ASSERT_EQ(round_trip.formats.size(), 1U);
    EXPECT_EQ(round_trip.formats[0].totalBytes, 345678901ULL);
    EXPECT_EQ(round_trip.formats[0].encoding, AudioEncoding::Flac);
    ASSERT_EQ(round_trip.artworks.size(), 1U);
    EXPECT_EQ(round_trip.artworks[0].role, ArtworkRole::FrontCover);
    ASSERT_EQ(round_trip.editorialArticles.size(), 1U);
    EXPECT_EQ(round_trip.editorialArticles[0].sourceName, "Wikipedia");

    const DiscSummary summary = make_disc_summary(round_trip);
    EXPECT_TRUE(summary.hasFrontCover);
    EXPECT_EQ(summary.trackCount, 3);
    EXPECT_EQ(summary.totalDurationSeconds, 240688 / 75);
}

// -----------------------------------------------------------------------------
// LibraryMetadataCache Sync Protocol Tests
// -----------------------------------------------------------------------------

TEST(LibraryMetadataCacheTest, ColdSyncBatchingUpToDateDeltaPruneAndOfflineFallback) {
    ScopedTempDir temp("sync");
    FakeSyncLibrary lib;

    DiscRecord d1 = make_sample_disc("Album 1", "Artist A", 30000, {0, 15000}, "", 1, 1);
    DiscRecord d2 = make_sample_disc("Album 2", "Artist B", 31000, {0, 15500}, "", 1, 1);
    DiscRecord d3 = make_sample_disc("Album 3", "Artist C", 32000, {0, 16000}, "", 1, 1);
    lib.discs[d1.discUid] = d1;
    lib.discs[d2.discUid] = d2;
    lib.discs[d3.discUid] = d3;
    lib.info.catalogRevision = 10;
    lib.playlists.push_back(PlaylistSummary{
        .playlistId = "pl-1",
        .revision = 1,
        .name = "Favorites",
        .itemCount = 2,
        .totalDurationSeconds = 400,
    });

    LibraryMetadataCache cache(lib.info.libraryId, temp.path());
    EXPECT_FALSE(cache.loadCachedSnapshot().has_value());

    // 1. Cold sync with batchSize = 2 fetches 3 discs across 2 batches (2, 1).
    const LibrarySyncResult sync1 = cache.syncFromLibrary(lib, 2);
    EXPECT_FALSE(sync1.fromOfflineFallback);
    EXPECT_FALSE(sync1.skippedBecauseUpToDate);
    EXPECT_EQ(sync1.fetchedDiscCount, 3U);
    EXPECT_EQ(sync1.deletedDiscCount, 0U);
    EXPECT_EQ(sync1.snapshot.catalogRevision, 10U);
    EXPECT_EQ(sync1.snapshot.discs.size(), 3U);
    EXPECT_EQ(sync1.snapshot.playlists.size(), 1U);
    EXPECT_EQ(lib.batchReadCalls, 2);
    ASSERT_EQ(lib.batchSizes.size(), 2U);
    EXPECT_EQ(lib.batchSizes[0], 2U);
    EXPECT_EQ(lib.batchSizes[1], 1U);

    // Store a cached thumbnail for d1 (to verify deletion pruning removes it later).
    const std::string fake_jpg = "fake-jpeg-bytes";
    const auto thumb_path = cache.storeCachedThumbnail(
        d1.discUid,
        ArtworkRole::FrontCover,
        0,
        ArtworkVariant::ThumbnailSmall,
        std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(fake_jpg.data()),
            fake_jpg.size()),
        ".jpg");
    EXPECT_TRUE(fs::exists(thumb_path));
    EXPECT_EQ(cache.findCachedThumbnail(
                  d1.discUid, ArtworkRole::FrontCover, 0, ArtworkVariant::ThumbnailSmall),
              thumb_path);

    // 2. Unchanged revision sync performs zero batch reads.
    lib.batchReadCalls = 0;
    lib.requestedUids.clear();
    const LibrarySyncResult sync2 = cache.syncFromLibrary(lib, 2);
    EXPECT_TRUE(sync2.skippedBecauseUpToDate);
    EXPECT_EQ(sync2.fetchedDiscCount, 0U);
    EXPECT_EQ(lib.batchReadCalls, 0);

    // 3. Delta sync: delete d1, bump d2's artworkRevision, add d4, leave d3 untouched.
    lib.discs.erase(d1.discUid);
    lib.discs[d2.discUid].artworkRevision = 2;
    DiscRecord d4 = make_sample_disc("Album 4", "Artist D", 33000, {0, 16500}, "", 1, 1);
    lib.discs[d4.discUid] = d4;
    lib.info.catalogRevision = 11;

    lib.batchReadCalls = 0;
    lib.requestedUids.clear();
    const LibrarySyncResult sync3 = cache.syncFromLibrary(lib, 50);
    EXPECT_FALSE(sync3.skippedBecauseUpToDate);
    EXPECT_EQ(sync3.fetchedDiscCount, 2U);
    EXPECT_EQ(sync3.deletedDiscCount, 1U);
    EXPECT_EQ(lib.batchReadCalls, 1);
    EXPECT_NE(std::find(lib.requestedUids.begin(), lib.requestedUids.end(), d2.discUid),
              lib.requestedUids.end());
    EXPECT_NE(std::find(lib.requestedUids.begin(), lib.requestedUids.end(), d4.discUid),
              lib.requestedUids.end());
    EXPECT_EQ(std::find(lib.requestedUids.begin(), lib.requestedUids.end(), d3.discUid),
              lib.requestedUids.end());
    EXPECT_FALSE(fs::exists(thumb_path));
    EXPECT_EQ(sync3.snapshot.discs.size(), 3U);

    // 4. Offline fallback preserves cached snapshot and flags online = false.
    lib.throwOffline = true;
    const LibrarySyncResult offline_res = cache.syncFromLibrary(lib, 50);
    EXPECT_TRUE(offline_res.fromOfflineFallback);
    EXPECT_FALSE(offline_res.snapshot.libraryInfo.online);
    EXPECT_EQ(offline_res.snapshot.catalogRevision, 11U);
    EXPECT_EQ(offline_res.snapshot.discs.size(), 3U);

    // 5. Offline with no cached snapshot propagates LibraryErrorKind::Offline.
    cache.clear();
    try {
        (void)cache.syncFromLibrary(lib, 50);
        FAIL() << "Expected LibraryError(Offline) when cache is empty";
    } catch (const LibraryError& err) {
        EXPECT_EQ(err.kind(), LibraryErrorKind::Offline);
    }
}

TEST(LibraryMetadataCacheTest, CorruptCacheIsTreatedAsMissAndRebuilt) {
    ScopedTempDir temp("corrupt");
    FakeSyncLibrary lib;
    DiscRecord d1 = make_sample_disc("Album 1", "Artist A", 30000, {0, 15000});
    lib.discs[d1.discUid] = d1;
    lib.info.catalogRevision = 5;

    LibraryMetadataCache cache(lib.info.libraryId, temp.path());
    fs::create_directories(cache.cacheDir());
    {
        std::ofstream bad(cache.catalogCachePath(), std::ios::binary | std::ios::trunc);
        bad << "{not valid json!!!";
    }

    EXPECT_FALSE(cache.loadCachedSnapshot().has_value());
    const LibrarySyncResult rebuilt = cache.syncFromLibrary(lib);
    EXPECT_EQ(rebuilt.fetchedDiscCount, 1U);
    EXPECT_EQ(rebuilt.snapshot.discs.size(), 1U);
    ASSERT_TRUE(cache.loadCachedSnapshot().has_value());
    EXPECT_EQ(cache.loadCachedSnapshot()->catalogRevision, 5U);
}

} // namespace
} // namespace mycds::library
