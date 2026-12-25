#include "domain/audio_format.hpp"
#include "library/disc_identity.hpp"
#include "library/image_codec.hpp"
#include "library/library_error.hpp"
#include "library/local_library.hpp"
#include "library/random_access_stream.hpp"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#include <gtest/gtest.h>

#ifdef MYCDS_HAVE_GDK_PIXBUF
#include <gdk-pixbuf/gdk-pixbuf.h>
#endif

namespace mycds::library {
namespace {

namespace fs = std::filesystem;

class ScopedTempDir {
public:
    explicit ScopedTempDir(const std::string& label) {
        path_ = fs::temp_directory_path() /
                ("mycds_lib_p4_" + label + "_" + std::to_string(static_cast<long>(::getpid())) +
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

class MemStream final : public ILibraryRandomAccessStream {
public:
    MemStream(std::string name, std::vector<std::byte> bytes)
        : name_(std::move(name)), bytes_(std::move(bytes)) {}

    std::string logicalName() const override { return name_; }
    std::uint64_t size() const noexcept override { return static_cast<std::uint64_t>(bytes_.size()); }

    std::size_t readAt(std::uint64_t byteOffset, std::span<std::byte> destination) override {
        if (byteOffset >= bytes_.size() || destination.empty()) {
            return 0;
        }
        const std::size_t avail = bytes_.size() - static_cast<std::size_t>(byteOffset);
        const std::size_t n = std::min(avail, destination.size());
        std::memcpy(destination.data(), bytes_.data() + static_cast<std::size_t>(byteOffset), n);
        return n;
    }

private:
    std::string name_;
    std::vector<std::byte> bytes_;
};

std::vector<std::byte> bytes_from_string(const std::string& s) {
    std::vector<std::byte> out(s.size());
    std::memcpy(out.data(), s.data(), s.size());
    return out;
}

std::vector<std::byte> make_pcm(std::size_t sectors) {
    const std::size_t samples = sectors * mycds::AudioFormat::kFramesPerSector * mycds::AudioFormat::kChannels;
    std::vector<std::byte> out(samples * 2U);
    for (std::size_t i = 0; i < samples; ++i) {
        const std::int16_t s = static_cast<std::int16_t>(((i * 97U) % 16000U) - 8000);
        out[i * 2U] = static_cast<std::byte>(s & 0xFF);
        out[i * 2U + 1U] = static_cast<std::byte>((s >> 8) & 0xFF);
    }
    return out;
}

DiscCreateParams make_cue_disc_params(
    const std::string& artist,
    const std::string& album,
    int year,
    std::size_t total_sectors,
    const std::string& edition = {},
    bool allow_dup = false) {
    DiscCreateParams p{};
    p.kind = DiscKind::Cdda;
    p.allowDuplicateToc = allow_dup;
    p.metadata.edition = edition;
    p.metadata.discMetadata.title = album;
    p.metadata.discMetadata.performer = artist;
    p.metadata.discMetadata.releaseYear = year;
    p.metadata.discMetadata.genre = "Rock";
    p.discInfo = mycds::DiscInfo{
        .firstTrack = 1,
        .lastTrack = 2,
        .startLba = 0,
        .endLba = static_cast<std::int64_t>(total_sectors),
    };
    const std::int64_t half = static_cast<std::int64_t>(total_sectors / 2U);
    p.tracks = {
        {.number = 1, .type = mycds::TrackType::Audio, .startLba = 0, .endLba = half, .index01Lba = 0},
        {.number = 2, .type = mycds::TrackType::Audio, .startLba = half, .endLba = static_cast<std::int64_t>(total_sectors), .index01Lba = half},
    };
    p.metadata.trackMetadata = {
        {.trackNumber = 1, .title = "Opening"},
        {.trackNumber = 2, .title = "Finale"},
    };
    return p;
}

std::string make_cue_text(const std::string& artist, const std::string& album, std::size_t total_sectors) {
    const std::int64_t half = static_cast<std::int64_t>(total_sectors / 2U);
    return "PERFORMER \"" + artist + "\"\n"
           "TITLE \"" + album + "\"\n"
           "FILE \"disc.bin\" BINARY\n"
           "  TRACK 01 AUDIO\n"
           "    TITLE \"Opening\"\n"
           "    INDEX 01 00:00:00\n"
           "  TRACK 02 AUDIO\n"
           "    TITLE \"Finale\"\n"
           "    INDEX 01 " + mycds::sectors_to_msf(half) + "\n";
}

void stage_cue_and_bin(
    LocalLibrary& lib,
    const TransactionId& tx,
    const std::string& uid,
    const std::string& cue_text,
    const std::vector<std::byte>& pcm_bytes) {
    MemStream cue_s("disc.cue", bytes_from_string(cue_text));
    MemStream bin_s("disc.bin", pcm_bytes);
    lib.writeDiscDataFile(tx, uid, "disc.cue", cue_s);
    lib.writeDiscDataFile(tx, uid, "disc.bin", bin_s);
    lib.registerDiscDataFormat(tx, uid, DiscDataFormat{
        .formatId = "cue+bin",
        .descriptor = DescriptorFormat::Cue,
        .encoding = AudioEncoding::RawPcmLe,
        .descriptorFilename = "disc.cue",
        .dataFiles = {"disc.bin"},
        .totalBytes = cue_s.size() + bin_s.size(),
        .lossless = true,
    });
}

#ifdef MYCDS_HAVE_GDK_PIXBUF
std::vector<std::byte> make_test_png(int width, int height) {
    GdkPixbuf* pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, width, height);
    gdk_pixbuf_fill(pb, 0x336699FFU);
    gchar* buf = nullptr;
    gsize sz = 0;
    GError* err = nullptr;
    const gboolean ok = gdk_pixbuf_save_to_buffer(pb, &buf, &sz, "png", &err, nullptr);
    g_object_unref(pb);
    EXPECT_TRUE(ok) << (err ? err->message : "png save failed");
    if (err) g_error_free(err);
    std::vector<std::byte> out(sz);
    std::memcpy(out.data(), buf, sz);
    g_free(buf);
    return out;
}
#endif

TEST(LocalLibraryTest, SanitizePathComponentCrossFilesystemSafe) {
    EXPECT_EQ(sanitize_path_component("AC/DC"), "AC_DC");
    EXPECT_EQ(sanitize_path_component("What's Going On?"), "What's Going On_");
    EXPECT_EQ(sanitize_path_component("2112: Deluxe... "), "2112_ Deluxe");
    EXPECT_EQ(sanitize_path_component("Мумий Тролль"), "Мумий Тролль");
    EXPECT_EQ(sanitize_path_component("   "), "Unknown");
    const std::string long_cyrillic = std::string(120, 'A') + "МорскаяМорскаяМорскаяМорскаяМорскаяМорскаяМорская";
    const std::string sanitized = sanitize_path_component(long_cyrillic);
    EXPECT_LE(sanitized.size(), 180U);
    // Ensure UTF-8 trailing byte is not a dangling lead byte.
    const auto last = static_cast<unsigned char>(sanitized.back());
    EXPECT_FALSE((last & 0xC0U) == 0xC0U);
}

TEST(LocalLibraryTest, CreateOpenRemountImportPlaybackAndRescan) {
    ScopedTempDir tmp("lifecycle");
    const fs::path lib_root = tmp.path() / "drive_mount_a";
    std::string original_lib_id;
    std::string disc_uid;
    constexpr std::size_t kSectors = 16;
    const auto pcm = make_pcm(kSectors);

    {
        auto lib = LocalLibrary::create(lib_root, "Archive HDD");
        original_lib_id = lib->getLibraryInfo().libraryId;
        EXPECT_TRUE(is_valid_uuid(original_lib_id));
        EXPECT_EQ(lib->getLibraryInfo().catalogRevision, 0U);

        const TransactionId tx = lib->beginTransaction();
        const auto params = make_cue_disc_params("Radiohead", "OK Computer", 1997, kSectors);
        disc_uid = lib->createDisc(tx, params);
        stage_cue_and_bin(*lib, tx, disc_uid, make_cue_text("Radiohead", "OK Computer", kSectors), pcm);

#ifdef MYCDS_HAVE_GDK_PIXBUF
        const auto png_bytes = make_test_png(600, 400);
        const ArtworkDescriptor art = lib->putDiscImage(tx, disc_uid, ArtworkWriteRequest{
            .role = ArtworkRole::FrontCover,
            .index = 0,
            .label = "Front Cover",
            .mimeType = "image/png",
            .data = png_bytes,
        });
        EXPECT_EQ(art.width, 600U);
        EXPECT_EQ(art.height, 400U);
#endif

        Playlist pl{};
        pl.summary.name = "Road Trip";
        pl.items = {{disc_uid, 1, "Opening", "Radiohead", "OK Computer", 0}};
        const std::string pl_id = lib->putPlaylist(tx, pl);
        EXPECT_TRUE(is_valid_uuid(pl_id));

        EXPECT_EQ(lib->commitTransaction(tx), 1U);
    }

    // Simulate external HDD remounted at a different path: libraryId remains identical!
    const fs::path remounted = tmp.path() / "drive_mount_b";
    fs::rename(lib_root, remounted);
    EXPECT_THROW((void)LocalLibrary::open(lib_root), LibraryError);

    auto reopened = LocalLibrary::open(remounted);
    EXPECT_EQ(reopened->getLibraryInfo().libraryId, original_lib_id);
    EXPECT_EQ(reopened->getLibraryInfo().catalogRevision, 1U);

    // Playback through virtual stream bridge yields sector-identical PCM.
    auto src = reopened->openDiscSource(disc_uid);
    ASSERT_NE(src, nullptr);
    EXPECT_EQ(src->readAudioSectors(0, kSectors), pcm);

#ifdef MYCDS_HAVE_GDK_PIXBUF
    // Verify auto-generated ThumbnailSmall (<=256px) and ThumbnailMedium (<=512px).
    const auto small_art = reopened->readDiscImages(
        disc_uid,
        ArtworkQuery{.role = ArtworkRole::FrontCover, .variant = ArtworkVariant::ThumbnailSmall, .maxCount = 1});
    ASSERT_EQ(small_art.size(), 1U);
    const auto small_dims = probe_image_dimensions(small_art[0].data);
    EXPECT_EQ(small_dims.width, 256U);
    EXPECT_LE(small_dims.height, 175U);

    const auto med_art = reopened->readDiscImages(
        disc_uid,
        ArtworkQuery{.role = ArtworkRole::FrontCover, .variant = ArtworkVariant::ThumbnailMedium, .maxCount = 1});
    ASSERT_EQ(med_art.size(), 1U);
    const auto med_dims = probe_image_dimensions(med_art[0].data);
    EXPECT_EQ(med_dims.width, 512U);
#endif

    // Self-healing rescan recovers catalog.json after deletion.
    fs::remove(remounted / ".mycds" / "catalog.json");
    const RescanReport report = reopened->rescan();
    EXPECT_EQ(report.discCount, 1U);
    EXPECT_EQ(report.playlistCount, 1U);
    EXPECT_EQ(reopened->listDiscs().size(), 1U);
    EXPECT_EQ(reopened->listPlaylists().size(), 1U);
}

TEST(LocalLibraryTest, DeduplicationConcurrentRaceMultiEditionAndMetadataCueSync) {
    ScopedTempDir tmp("dedup");
    auto lib = LocalLibrary::create(tmp.path() / "lib", "Shared");
    constexpr std::size_t kSectors = 12;
    const auto pcm = make_pcm(kSectors);
    const auto params = make_cue_disc_params("Pink Floyd", "Animals", 1977, kSectors);
    const std::string cue = make_cue_text("Pink Floyd", "Animals", kSectors);

    // 2-transaction concurrent duplicate import race.
    const TransactionId tx_a = lib->beginTransaction();
    const TransactionId tx_b = lib->beginTransaction();
    const std::string uid_a = lib->createDisc(tx_a, params);
    const std::string uid_b = lib->createDisc(tx_b, params);
    EXPECT_EQ(uid_a, uid_b);
    stage_cue_and_bin(*lib, tx_a, uid_a, cue, pcm);
    stage_cue_and_bin(*lib, tx_b, uid_b, cue, pcm);

    EXPECT_EQ(lib->commitTransaction(tx_a), 1U);
    try {
        (void)lib->commitTransaction(tx_b);
        FAIL() << "Expected AlreadyExists on concurrent duplicate commit";
    } catch (const LibraryError& err) {
        EXPECT_EQ(err.kind(), LibraryErrorKind::AlreadyExists);
        EXPECT_EQ(err.conflictingEntityId(), uid_a);
    }

    // Staging dir for aborted/failed transaction must be purged.
    EXPECT_FALSE(fs::exists(tmp.path() / "lib" / ".mycds" / "staging" / tx_b.value));

    // Single-user pre-flight duplicate rejection.
    const TransactionId tx_c = lib->beginTransaction();
    try {
        (void)lib->createDisc(tx_c, params);
        FAIL() << "Expected AlreadyExists on pre-flight duplicate createDisc";
    } catch (const LibraryError& err) {
        EXPECT_EQ(err.kind(), LibraryErrorKind::AlreadyExists);
        EXPECT_EQ(err.conflictingEntityId(), uid_a);
    }

    // Intentional multi-edition override succeeds with distinct non-empty edition.
    const auto jp_params = make_cue_disc_params("Pink Floyd", "Animals", 1977, kSectors, "Japan CD", true);
    const std::string uid_jp = lib->createDisc(tx_c, jp_params);
    EXPECT_NE(uid_jp, uid_a);
    stage_cue_and_bin(*lib, tx_c, uid_jp, cue, pcm);
    EXPECT_EQ(lib->commitTransaction(tx_c), 2U);

    // Disjoint metadata updates auto-merge; overlapping edits conflict.
    const TransactionId tx_u1 = lib->beginTransaction();
    const TransactionId tx_u2 = lib->beginTransaction();
    lib->writeDiscMeta(tx_u1, uid_a, DiscMetadataUpdate{
        .discMetadata = {.title = "Animals (Updated)", .performer = "Pink Floyd", .releaseYear = 1977},
        .trackMetadata = {{.trackNumber = 1, .title = "Pigs on the Wing 1"}, {.trackNumber = 2, .title = "Dogs"}},
    });
    lib->writeDiscMeta(tx_u2, uid_jp, DiscMetadataUpdate{
        .discMetadata = {.title = "Animals (JP)", .performer = "Pink Floyd", .releaseYear = 1977},
        .edition = "Japan CD",
    });
    EXPECT_EQ(lib->commitTransaction(tx_u1), 3U);
    EXPECT_EQ(lib->commitTransaction(tx_u2), 4U);

    // Verify .cue file was refreshed safely while keeping audio playable.
    auto src = lib->openDiscSource(uid_a);
    EXPECT_EQ(src->getDiscMetadata().title, "Animals (Updated)");
    EXPECT_EQ(src->readAudioSectors(0, kSectors), pcm);

    const TransactionId tx_c1 = lib->beginTransaction();
    const TransactionId tx_c2 = lib->beginTransaction();
    lib->writeDiscMeta(tx_c1, uid_a, DiscMetadataUpdate{.discMetadata = {.title = "Win", .performer = "Pink Floyd"}});
    lib->writeDiscMeta(tx_c2, uid_a, DiscMetadataUpdate{.discMetadata = {.title = "Lose", .performer = "Pink Floyd"}});
    EXPECT_EQ(lib->commitTransaction(tx_c1), 5U);
    try {
        (void)lib->commitTransaction(tx_c2);
        FAIL() << "Expected TransactionConflict";
    } catch (const LibraryError& err) {
        EXPECT_EQ(err.kind(), LibraryErrorKind::TransactionConflict);
    }
    EXPECT_EQ(lib->readDiscMeta(uid_a).discMetadata.title, "Win");
}

TEST(LocalLibraryTest, RollbackOnTruncatedDataAndFolderCollisionDisambiguation) {
    ScopedTempDir tmp("crash_collision");
    auto lib = LocalLibrary::create(tmp.path() / "lib", "Safety");

    // 1. Truncated audio file must fail commit validation and leave catalog empty.
    const TransactionId tx_bad = lib->beginTransaction();
    const auto params_bad = make_cue_disc_params("Band", "Broken", 2000, 20);
    const std::string uid_bad = lib->createDisc(tx_bad, params_bad);
    stage_cue_and_bin(*lib, tx_bad, uid_bad, make_cue_text("Band", "Broken", 20), make_pcm(5)); // truncated!
    try {
        (void)lib->commitTransaction(tx_bad);
        FAIL() << "Expected CorruptData on truncated staged image";
    } catch (const LibraryError& err) {
        EXPECT_EQ(err.kind(), LibraryErrorKind::CorruptData);
    }
    EXPECT_TRUE(lib->listDiscs().empty());
    EXPECT_FALSE(fs::exists(tmp.path() / "lib" / ".mycds" / "staging" / tx_bad.value));

    // 2. Two distinct discs sharing Artist + Year + Album get disambiguated folders.
    const TransactionId tx_ok = lib->beginTransaction();
    const auto d1 = make_cue_disc_params("Artist/X", "Album?", 1999, 10);
    const auto d2 = make_cue_disc_params("Artist/X", "Album?", 1999, 12); // different endLba -> distinct DiscUid
    const std::string uid1 = lib->createDisc(tx_ok, d1);
    const std::string uid2 = lib->createDisc(tx_ok, d2);
    EXPECT_NE(uid1, uid2);
    stage_cue_and_bin(*lib, tx_ok, uid1, make_cue_text("Artist/X", "Album?", 10), make_pcm(10));
    stage_cue_and_bin(*lib, tx_ok, uid2, make_cue_text("Artist/X", "Album?", 12), make_pcm(12));
    EXPECT_EQ(lib->commitTransaction(tx_ok), 1U);
    EXPECT_EQ(lib->listDiscs().size(), 2U);

    // 3. Orphan staging cleanup removes stale directories.
    const fs::path orphan = tmp.path() / "lib" / ".mycds" / "staging" / "stale-tx-dir";
    fs::create_directories(orphan);
    EXPECT_EQ(lib->cleanupOrphanStaging(std::chrono::seconds(0)), 1U);
    EXPECT_FALSE(fs::exists(orphan));
}

TEST(LocalLibraryTest, CatalogCacheUsesTtlAndFileStampToAvoidRereads) {
    ScopedTempDir tmp("catalog_cache");
    const fs::path lib_root = tmp.path() / "lib";
    auto lib1 = LocalLibrary::create(lib_root, "Cached Lib");
    auto lib2 = LocalLibrary::open(lib_root);
    lib1->setCatalogCacheTtl(std::chrono::milliseconds(50));

    // Initial write populates cache without requiring a re-read.
    const std::uint64_t initial_reads = lib1->catalogDiskReadCount();
    const auto empty_discs = lib1->listDiscs();
    EXPECT_TRUE(empty_discs.empty());
    EXPECT_EQ(lib1->catalogDiskReadCount(), initial_reads);

    // Repeated reads within TTL hit in-memory cache with zero disk reads.
    (void)lib1->getLibraryInfo();
    (void)lib1->listDiscRevisions();
    (void)lib1->listDiscs();
    EXPECT_EQ(lib1->catalogDiskReadCount(), initial_reads);

    // After TTL expires with an unchanged file stamp, catalog.json is NOT re-read.
    std::this_thread::sleep_for(std::chrono::milliseconds(70));
    EXPECT_TRUE(lib1->listDiscs().empty());
    EXPECT_EQ(lib1->catalogDiskReadCount(), initial_reads);

    // External commit from a second LocalLibrary instance atomically replaces catalog.json.
    const TransactionId tx = lib2->beginTransaction();
    const auto params = make_cue_disc_params("Cache Band", "Cache Album", 2005, 8);
    const std::string uid = lib2->createDisc(tx, params);
    stage_cue_and_bin(*lib2, tx, uid, make_cue_text("Cache Band", "Cache Album", 8), make_pcm(8));
    EXPECT_EQ(lib2->commitTransaction(tx), 1U);

    // Within TTL, lib1 still serves its cached snapshot (no stat or read).
    EXPECT_TRUE(lib1->listDiscs().empty());
    EXPECT_EQ(lib1->catalogDiskReadCount(), initial_reads);

    // After TTL expires, stamp change (new inode/size/mtime) triggers exactly one reload.
    std::this_thread::sleep_for(std::chrono::milliseconds(70));
    const auto updated = lib1->listDiscs();
    ASSERT_EQ(updated.size(), 1U);
    EXPECT_EQ(updated[0].title, "Cache Album");
    EXPECT_EQ(lib1->catalogDiskReadCount(), initial_reads + 1U);

    // Further unchanged reads after expiry stay cached (no additional full reads).
    std::this_thread::sleep_for(std::chrono::milliseconds(70));
    EXPECT_EQ(lib1->listDiscs().size(), 1U);
    EXPECT_EQ(lib1->catalogDiskReadCount(), initial_reads + 1U);

    // Explicit invalidation forces a fresh check on the next read.
    lib1->invalidateCatalogCache();
    EXPECT_EQ(lib1->listDiscs().size(), 1U);
    EXPECT_EQ(lib1->catalogDiskReadCount(), initial_reads + 2U);
}

} // namespace
} // namespace mycds::library
