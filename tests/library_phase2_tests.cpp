#include "library/disc_identity.hpp"
#include "library/library_error.hpp"
#include "library/library_metadata_cache.hpp"
#include "library/mock_library.hpp"

#include <cstring>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>

#include <gtest/gtest.h>

namespace mycds::library {
namespace {

namespace fs = std::filesystem;

DiscCreateParams make_cdda_params(
    const std::string& performer,
    const std::string& title,
    std::int64_t end_lba,
    const std::vector<std::int64_t>& starts,
    const std::string& edition = {},
    bool allow_dup = false) {
    DiscCreateParams p{};
    p.kind = DiscKind::Cdda;
    p.allowDuplicateToc = allow_dup;
    p.metadata.edition = edition;
    p.metadata.discMetadata.performer = performer;
    p.metadata.discMetadata.title = title;
    p.discInfo = mycds::DiscInfo{
        .firstTrack = 1,
        .lastTrack = static_cast<int>(starts.size()),
        .startLba = 0,
        .endLba = end_lba,
    };
    for (std::size_t i = 0; i < starts.size(); ++i) {
        const std::int64_t end = (i + 1U < starts.size()) ? starts[i + 1U] : end_lba;
        p.tracks.push_back(mycds::TrackInfo{
            .number = static_cast<int>(i + 1U),
            .type = mycds::TrackType::Audio,
            .startLba = starts[i],
            .endLba = end,
            .index01Lba = starts[i],
        });
    }
    return p;
}

TEST(MockLibraryTest, DefaultFixtureContainsExpectedAlbumsArtworkAndPlaylist) {
    const auto lib = create_default_mock_library();
    const auto info = lib->getLibraryInfo();
    EXPECT_EQ(info.type, LibraryType::Mock);
    EXPECT_TRUE(info.online);

    const auto discs = lib->listDiscs();
    EXPECT_EQ(discs.size(), 7U);

    bool found_dsotm = false;
    bool found_cyrillic = false;
    for (const auto& summary : discs) {
        EXPECT_TRUE(is_valid_uuid(summary.discUid));
        EXPECT_FALSE(summary.tocSignature.empty());
        EXPECT_TRUE(summary.hasFrontCover);
        if (summary.title == "The Dark Side of the Moon") {
            found_dsotm = true;
            EXPECT_EQ(summary.releaseYear, 1973);
            const auto rec = lib->readDiscMeta(summary.discUid);
            EXPECT_EQ(rec.editorialArticles.size(), 3U);
            EXPECT_EQ(rec.artworks.size(), 4U);

            const auto cover_only = lib->readDiscImages(
                summary.discUid,
                ArtworkQuery{
                    .role = ArtworkRole::FrontCover,
                    .variant = ArtworkVariant::ThumbnailSmall,
                    .maxCount = 1,
                });
            ASSERT_EQ(cover_only.size(), 1U);
            EXPECT_EQ(cover_only[0].descriptor.role, ArtworkRole::FrontCover);
            EXPECT_EQ(cover_only[0].variant, ArtworkVariant::ThumbnailSmall);
            EXPECT_FALSE(cover_only[0].data.empty());

            EXPECT_THROW(
                (void)lib->openDiscSource(summary.discUid),
                LibraryError);
        }
        if (summary.title == "Морская") {
            found_cyrillic = true;
            EXPECT_EQ(summary.performer, "Мумий Тролль");
        }
    }
    EXPECT_TRUE(found_dsotm);
    EXPECT_TRUE(found_cyrillic);

    const auto playlists = lib->listPlaylists();
    ASSERT_EQ(playlists.size(), 1U);
    const auto pl = lib->readPlaylist(playlists[0].playlistId);
    EXPECT_EQ(pl.items.size(), 3U);
}

TEST(MockLibraryTest, RejectsDoubleImportAndConcurrentDuplicateRace) {
    MockLibrary lib;
    const DiscCreateParams params = make_cdda_params("Radiohead", "OK Computer", 240688, {0, 21330, 50093});

    // Two concurrent transactions start at baseCatalogRevision = 0.
    const TransactionId tx_a = lib.beginTransaction();
    const TransactionId tx_b = lib.beginTransaction();

    const std::string uid_a = lib.createDisc(tx_a, params);
    const std::string uid_b = lib.createDisc(tx_b, params);
    EXPECT_EQ(uid_a, uid_b); // Deterministic UUIDv5!

    lib.registerDiscDataFormat(tx_a, uid_a, DiscDataFormat{
        .formatId = "toc+bin",
        .descriptor = DescriptorFormat::Toc,
        .encoding = AudioEncoding::RawPcmBe,
        .descriptorFilename = "disc.toc",
        .dataFiles = {"disc.bin"},
    });
    lib.registerDiscDataFormat(tx_b, uid_b, DiscDataFormat{
        .formatId = "cue+flac",
        .descriptor = DescriptorFormat::Cue,
        .encoding = AudioEncoding::Flac,
        .descriptorFilename = "disc.cue",
        .dataFiles = {"disc.flac"},
    });

    // User A commits first -> succeeds.
    EXPECT_EQ(lib.commitTransaction(tx_a), 1U);

    // User B commits second -> rejected atomically with AlreadyExists!
    try {
        (void)lib.commitTransaction(tx_b);
        FAIL() << "Expected AlreadyExists on concurrent duplicate import commit";
    } catch (const LibraryError& err) {
        EXPECT_EQ(err.kind(), LibraryErrorKind::AlreadyExists);
        EXPECT_EQ(err.conflictingEntityId(), uid_a);
    }

    EXPECT_EQ(lib.listDiscs().size(), 1U);

    // Subsequent single-user pre-flight createDisc rejects immediately.
    const TransactionId tx_c = lib.beginTransaction();
    try {
        (void)lib.createDisc(tx_c, params);
        FAIL() << "Expected AlreadyExists on pre-flight duplicate createDisc";
    } catch (const LibraryError& err) {
        EXPECT_EQ(err.kind(), LibraryErrorKind::AlreadyExists);
        EXPECT_EQ(err.conflictingEntityId(), uid_a);
    }

    // Intentional multi-edition override requires non-empty distinct edition.
    const DiscCreateParams empty_ed =
        make_cdda_params("Radiohead", "OK Computer", 240688, {0, 21330, 50093}, "  ", true);
    EXPECT_THROW((void)lib.createDisc(tx_c, empty_ed), LibraryError);

    const DiscCreateParams jp_ed =
        make_cdda_params("Radiohead", "OK Computer", 240688, {0, 21330, 50093}, "1997 Japan Pressing", true);
    const std::string uid_jp = lib.createDisc(tx_c, jp_ed);
    EXPECT_NE(uid_jp, uid_a);
    lib.registerDiscDataFormat(tx_c, uid_jp, DiscDataFormat{
        .formatId = "cue+bin",
        .descriptor = DescriptorFormat::Cue,
        .encoding = AudioEncoding::RawPcmLe,
        .descriptorFilename = "disc.cue",
        .dataFiles = {"disc.bin"},
    });
    EXPECT_EQ(lib.commitTransaction(tx_c), 2U);

    const auto by_toc = lib.findDiscsByToc(compute_toc_signature(params.discInfo, params.tracks));
    EXPECT_EQ(by_toc.size(), 2U);
}

TEST(MockLibraryTest, DisjointTransactionsAutoMergeAndOverlappingEditsConflict) {
    MockLibrary lib;

    // Seed two distinct MetadataOnly discs.
    DiscCreateParams a{};
    a.kind = DiscKind::MetadataOnly;
    a.metadata.discMetadata.performer = "Artist A";
    a.metadata.discMetadata.title = "Album A";
    a.tracks = {{.number = 1, .type = mycds::TrackType::Audio, .startLba = 0, .endLba = 7500, .index01Lba = 0}};

    DiscCreateParams b = a;
    b.metadata.discMetadata.title = "Album B";

    const TransactionId seed = lib.beginTransaction();
    const std::string uid_a = lib.createDisc(seed, a);
    const std::string uid_b = lib.createDisc(seed, b);
    ASSERT_EQ(lib.commitTransaction(seed), 1U);

    // Two concurrent transactions editing DISJOINT discs both commit cleanly.
    const TransactionId tx1 = lib.beginTransaction();
    const TransactionId tx2 = lib.beginTransaction();
    lib.writeDiscMeta(tx1, uid_a, DiscMetadataUpdate{.discMetadata = {.title = "Album A v2", .performer = "Artist A"}});
    lib.writeDiscMeta(tx2, uid_b, DiscMetadataUpdate{.discMetadata = {.title = "Album B v2", .performer = "Artist B"}});
    EXPECT_EQ(lib.commitTransaction(tx1), 2U);
    EXPECT_EQ(lib.commitTransaction(tx2), 3U);

    // Two concurrent transactions editing the SAME disc -> second fails with TransactionConflict.
    const TransactionId tx3 = lib.beginTransaction();
    const TransactionId tx4 = lib.beginTransaction();
    lib.writeDiscMeta(tx3, uid_a, DiscMetadataUpdate{.discMetadata = {.title = "Win", .performer = "Artist A"}});
    lib.writeDiscMeta(tx4, uid_a, DiscMetadataUpdate{.discMetadata = {.title = "Lose", .performer = "Artist A"}});
    EXPECT_EQ(lib.commitTransaction(tx3), 4U);
    try {
        (void)lib.commitTransaction(tx4);
        FAIL() << "Expected TransactionConflict";
    } catch (const LibraryError& err) {
        EXPECT_EQ(err.kind(), LibraryErrorKind::TransactionConflict);
        EXPECT_EQ(err.conflictingEntityId(), uid_a);
    }
    EXPECT_EQ(lib.readDiscMeta(uid_a).discMetadata.title, "Win");
}

TEST(MockLibraryTest, SyncsWithLibraryMetadataCacheAndSupportsOfflineFallback) {
    const fs::path temp_dir =
        fs::temp_directory_path() / ("mycds_mock_sync_" + std::to_string(static_cast<long>(::getpid())));
    std::error_code ec;
    fs::remove_all(temp_dir, ec);

    const auto lib = create_default_mock_library();
    LibraryMetadataCache cache(lib->getLibraryInfo().libraryId, temp_dir);

    const auto first = cache.syncFromLibrary(*lib);
    EXPECT_FALSE(first.fromOfflineFallback);
    EXPECT_EQ(first.fetchedDiscCount, 7U);
    EXPECT_EQ(first.snapshot.playlists.size(), 1U);

    const auto second = cache.syncFromLibrary(*lib);
    EXPECT_TRUE(second.skippedBecauseUpToDate);
    EXPECT_EQ(second.fetchedDiscCount, 0U);

    lib->setOnline(false);
    const auto offline = cache.syncFromLibrary(*lib);
    EXPECT_TRUE(offline.fromOfflineFallback);
    EXPECT_FALSE(offline.snapshot.libraryInfo.online);
    EXPECT_EQ(offline.snapshot.discs.size(), 7U);

    fs::remove_all(temp_dir, ec);
}

} // namespace
} // namespace mycds::library
