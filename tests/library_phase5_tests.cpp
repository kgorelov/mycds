#include "cli/command_loop.hpp"
#include "domain/audio_format.hpp"
#include "library/disc_enrichment.hpp"
#include "library/disc_importer.hpp"
#include "library/http_client.hpp"
#include "library/library_error.hpp"
#include "library/local_library.hpp"
#include "metadata/metadata_store.hpp"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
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
                ("mycds_lib_p5_" + label + "_" + std::to_string(static_cast<long>(::getpid())) +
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

class MockHttpClient final : public IHttpClient {
public:
    std::map<std::string, HttpResponse> responses{};
    std::vector<std::string> requestedUrls{};
    bool failAll{false};

    HttpResponse get(
        const std::string& url,
        const std::string& /*user_agent*/,
        long /*connect_timeout_ms*/,
        long /*request_timeout_ms*/) override {
        requestedUrls.push_back(url);
        if (failAll) {
            throw LibraryError(LibraryErrorKind::Offline, "Simulated offline network");
        }
        for (const auto& [needle, resp] : responses) {
            if (url.find(needle) != std::string::npos) {
                return resp;
            }
        }
        return HttpResponse{.statusCode = 404};
    }
};

class SilentCddbTransport final : public mycds::CddbHttpTransport {
public:
    std::string performGet(const std::string&, long, long) override {
        return "202 No match for disc ID\r\n";
    }
};

std::vector<std::byte> to_bytes(std::string_view s) {
    std::vector<std::byte> out(s.size());
    std::memcpy(out.data(), s.data(), s.size());
    return out;
}

std::vector<std::byte> make_pcm(std::size_t sectors) {
    const std::size_t samples = sectors * mycds::AudioFormat::kFramesPerSector * mycds::AudioFormat::kChannels;
    std::vector<std::byte> out(samples * 2U);
    for (std::size_t i = 0; i < samples; ++i) {
        const std::int16_t s = static_cast<std::int16_t>(((i * 73U) % 14000U) - 7000);
        out[i * 2U] = static_cast<std::byte>(s & 0xFF);
        out[i * 2U + 1U] = static_cast<std::byte>((s >> 8) & 0xFF);
    }
    return out;
}

void write_bytes(const fs::path& p, const std::vector<std::byte>& data) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(out.is_open()) << p;
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    ASSERT_TRUE(out.good());
}

void write_text(const fs::path& p, std::string_view s) {
    write_bytes(p, to_bytes(s));
}

#ifdef MYCDS_HAVE_GDK_PIXBUF
std::vector<std::byte> make_png(int w, int h, guint32 rgba) {
    GdkPixbuf* pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, w, h);
    gdk_pixbuf_fill(pb, rgba);
    gchar* buf = nullptr;
    gsize sz = 0;
    GError* err = nullptr;
    const gboolean ok = gdk_pixbuf_save_to_buffer(pb, &buf, &sz, "png", &err, nullptr);
    g_object_unref(pb);
    EXPECT_TRUE(ok);
    if (err) g_error_free(err);
    std::vector<std::byte> out(sz);
    std::memcpy(out.data(), buf, sz);
    g_free(buf);
    return out;
}
#endif

TEST(DiscEnrichmentTest, UrlEncodeHandlesSpacesAndUtf8) {
    EXPECT_EQ(url_encode("OK Computer"), "OK%20Computer");
    EXPECT_EQ(url_encode("a-b_c.d~e"), "a-b_c.d~e");
}

TEST(DiscImporterTest, ImportsWithLocalAssetsAndOnlineEnrichmentAndSkipsDuplicateBeforeHttp) {
    ScopedTempDir tmp("import_enrich");
    const fs::path src_dir = tmp.path() / "source_album";
    fs::create_directories(src_dir);

    constexpr std::size_t kSectors = 16;
    const auto pcm = make_pcm(kSectors);
    const fs::path cue_path = src_dir / "album.cue";
    write_bytes(src_dir / "album.bin", pcm);
    write_text(cue_path,
               "FILE \"album.bin\" BINARY\n"
               "  TRACK 01 AUDIO\n"
               "    INDEX 01 00:00:00\n"
               "  TRACK 02 AUDIO\n"
               "    INDEX 01 00:00:08\n");

#ifdef MYCDS_HAVE_GDK_PIXBUF
    const auto local_front_png = make_png(400, 400, 0xFF0000FFU);
    const auto remote_back_png = make_png(300, 300, 0x00FF00FFU);
    write_bytes(src_dir / "cover.png", local_front_png);
#endif

    auto http = std::make_shared<MockHttpClient>();
    http->responses["musicbrainz.org/ws/2/discid/"] = HttpResponse{
        .statusCode = 200,
        .contentType = "application/json",
        .body = to_bytes(
            R"({
                "releases": [{
                    "id": "mbid-1234",
                    "title": "Enriched Album",
                    "date": "2001-05-14",
                    "artist-credit": [{"name": "Enriched Artist"}],
                    "media": [{
                        "tracks": [
                            {"position": 1, "title": "First Song"},
                            {"position": 2, "title": "Second Song"}
                        ]
                    }],
                    "relations": [{
                        "type": "wikipedia",
                        "url": {"resource": "https://en.wikipedia.org/wiki/Enriched_Album"}
                    }]
                }]
            })"),
    };
#ifdef MYCDS_HAVE_GDK_PIXBUF
    http->responses["coverartarchive.org/release/mbid-1234"] = HttpResponse{
        .statusCode = 200,
        .contentType = "application/json",
        .body = to_bytes(
            R"({
                "images": [
                    {"front": true, "image": "https://example.test/remote_front.png"},
                    {"back": true, "image": "https://example.test/remote_back.png"}
                ]
            })"),
    };
    http->responses["example.test/remote_back.png"] = HttpResponse{
        .statusCode = 200,
        .contentType = "image/png",
        .body = remote_back_png,
    };
#endif
    http->responses["en.wikipedia.org/api/rest_v1/page/summary/Enriched_Album"] = HttpResponse{
        .statusCode = 200,
        .contentType = "application/json",
        .body = to_bytes(
            R"({
                "type": "standard",
                "extract": "Enriched Album is a 2001 studio album.",
                "content_urls": {"desktop": {"page": "https://en.wikipedia.org/wiki/Enriched_Album"}}
            })"),
    };

    auto pipeline = std::make_shared<DiscEnrichmentPipeline>(
        http, std::make_shared<SilentCddbTransport>());
    DiscImporter importer(pipeline);

    auto lib = LocalLibrary::create(tmp.path() / "lib", "Test Lib");
    const ImportResult res = importer.importImage(*lib, ImportOptions{
        .descriptorPath = cue_path,
        .enrich = true,
        .enrichmentCacheRoot = tmp.path() / "enrich_cache",
    });

    EXPECT_EQ(res.title, "Enriched Album");
    EXPECT_EQ(res.performer, "Enriched Artist");
    EXPECT_EQ(res.copiedFileCount, 2U);
    EXPECT_EQ(res.articleCount, 1U);
#ifdef MYCDS_HAVE_GDK_PIXBUF
    // Local front cover preserved + remote back inlay fetched (remote front skipped!).
    EXPECT_EQ(res.artworkCount, 2U);
#endif

    const DiscRecord rec = lib->readDiscMeta(res.discUid);
    EXPECT_EQ(rec.discMetadata.releaseYear, 2001);
    ASSERT_EQ(rec.trackMetadata.size(), 2U);
    EXPECT_EQ(rec.trackMetadata[0].title, "First Song");
    ASSERT_EQ(rec.editorialArticles.size(), 1U);
    EXPECT_EQ(rec.editorialArticles[0].sourceName, "Wikipedia");

    // Verify playback through LocalLibrary yields identical PCM.
    auto src = lib->openDiscSource(res.discUid);
    EXPECT_EQ(src->readAudioSectors(0, kSectors), pcm);

    // Re-import must fail with AlreadyExists BEFORE issuing any HTTP request!
    http->requestedUrls.clear();
    try {
        (void)importer.importImage(*lib, ImportOptions{
            .descriptorPath = cue_path,
            .enrich = true,
            .enrichmentCacheRoot = tmp.path() / "enrich_cache",
        });
        FAIL() << "Expected AlreadyExists on duplicate import";
    } catch (const LibraryError& err) {
        EXPECT_EQ(err.kind(), LibraryErrorKind::AlreadyExists);
        EXPECT_EQ(err.conflictingEntityId(), res.discUid);
    }
    EXPECT_TRUE(http->requestedUrls.empty());

    // Offline enrichment failure with an empty cache produces warnings without blocking import.
    http->failAll = true;
    const ImportResult jp_res = importer.importImage(*lib, ImportOptions{
        .descriptorPath = cue_path,
        .edition = "Japan Edition",
        .allowDuplicateToc = true,
        .enrich = true,
        .enrichmentCacheRoot = tmp.path() / "empty_enrich_cache",
    });
    EXPECT_NE(jp_res.discUid, res.discUid);
    EXPECT_FALSE(jp_res.warnings.empty());

    // Whereas an import reusing the populated cache succeeds with zero HTTP requests.
    http->requestedUrls.clear();
    const ImportResult uk_res = importer.importImage(*lib, ImportOptions{
        .descriptorPath = cue_path,
        .edition = "UK Edition",
        .allowDuplicateToc = true,
        .enrich = true,
        .enrichmentCacheRoot = tmp.path() / "enrich_cache",
    });
    EXPECT_NE(uk_res.discUid, res.discUid);
    EXPECT_TRUE(http->requestedUrls.empty());
    EXPECT_TRUE(uk_res.warnings.empty());
}

TEST(DiscImporterTest, CliLibrarySubcommandsWorkEndToEnd) {
    ScopedTempDir tmp("cli");
    const fs::path lib_dir = tmp.path() / "my_lib";
    const fs::path src_dir = tmp.path() / "src";
    fs::create_directories(src_dir);

    write_bytes(src_dir / "disc.bin", make_pcm(8));
    const fs::path cue_path = src_dir / "disc.cue";
    write_text(cue_path,
               "PERFORMER \"CLI Band\"\n"
               "TITLE \"CLI Album\"\n"
               "FILE \"disc.bin\" BINARY\n"
               "  TRACK 01 AUDIO\n"
               "    TITLE \"One\"\n"
               "    INDEX 01 00:00:00\n");

    auto run_cli = [](std::vector<std::string> args) {
        std::vector<const char*> argv;
        argv.push_back("cdplayer");
        for (const auto& a : args) argv.push_back(a.c_str());
        std::istringstream in;
        std::ostringstream out;
        std::ostringstream err;
        const int rc = mycds::run_cdplayer_cli(static_cast<int>(argv.size()), argv.data(), in, out, err);
        return std::tuple{rc, out.str(), err.str()};
    };

    const auto [init_rc, init_out, init_err] = run_cli({"library", "init", lib_dir.string(), "--name", "CLI Lib"});
    EXPECT_EQ(init_rc, 0) << init_err;
    EXPECT_NE(init_out.find("CLI Lib"), std::string::npos);

    const auto [imp_rc, imp_out, imp_err] =
        run_cli({"library", "import", cue_path.string(), "--library", lib_dir.string(), "--no-enrich"});
    EXPECT_EQ(imp_rc, 0) << imp_err;
    EXPECT_NE(imp_out.find("CLI Album"), std::string::npos);

    const auto [list_rc, list_out, list_err] = run_cli({"library", "list", "--library", lib_dir.string()});
    EXPECT_EQ(list_rc, 0) << list_err;
    EXPECT_NE(list_out.find("CLI Band - CLI Album"), std::string::npos);

    const auto [scan_rc, scan_out, scan_err] = run_cli({"library", "rescan", "--library", lib_dir.string()});
    EXPECT_EQ(scan_rc, 0) << scan_err;
    EXPECT_NE(scan_out.find("discs=1"), std::string::npos);
}

TEST(DiscImporterTest, ImportingCdrdaoCueWithSiblingTocPreservesBigEndianPlayback) {
    ScopedTempDir tmp("cdrdao_cue_be");
    const fs::path src_dir = tmp.path() / "src";
    const fs::path lib_dir = tmp.path() / "lib";
    fs::create_directories(src_dir);

    constexpr std::size_t kSectors = 8;
    const auto pcm_le = make_pcm(kSectors);
    std::vector<std::byte> pcm_be = pcm_le;
    for (std::size_t i = 0; i + 1U < pcm_be.size(); i += 2U) {
        std::swap(pcm_be[i], pcm_be[i + 1U]);
    }

    write_bytes(src_dir / "album.bin", pcm_be);
    write_text(src_dir / "album.toc",
               "CD_DA\n"
               "TRACK AUDIO\n"
               "FILE \"album.bin\" 0 00:00:08\n");
    const fs::path cue_path = src_dir / "album.cue";
    write_text(cue_path,
               "PERFORMER \"BE Band\"\n"
               "TITLE \"BE Album\"\n"
               "FILE \"album.bin\" BINARY\n"
               "  TRACK 01 AUDIO\n"
               "    INDEX 01 00:00:00\n");

    auto lib = LocalLibrary::create(lib_dir, "BE Test Lib");
    DiscImporter importer;
    const ImportResult res = importer.importImage(*lib, ImportOptions{
        .descriptorPath = cue_path,
        .enrich = false,
    });

    const DiscRecord rec = lib->readDiscMeta(res.discUid);
    ASSERT_EQ(rec.formats.size(), 1U);
    EXPECT_EQ(rec.formats[0].encoding, AudioEncoding::RawPcmBe);
    EXPECT_EQ(rec.formats[0].descriptorFilename, "disc.cue");
    ASSERT_EQ(rec.formats[0].dataFiles.size(), 1U);
    EXPECT_EQ(rec.formats[0].dataFiles[0], "disc.bin");

    // Imported .cue must be normalized to disc.cue / disc.bin and self-describing with MOTOROLA.
    auto cue_stream = lib->openDiscFileStream(res.discUid, "disc.cue");
    std::string imported_cue(static_cast<std::size_t>(cue_stream->size()), '\0');
    const std::size_t n = cue_stream->readAt(
        0, std::span<std::byte>(reinterpret_cast<std::byte*>(imported_cue.data()), imported_cue.size()));
    ASSERT_EQ(n, imported_cue.size());
    EXPECT_NE(imported_cue.find("FILE \"disc.bin\" MOTOROLA"), std::string::npos);

    // Playback through LocalLibrary yields clean little-endian PCM matching the original audio!
    auto src = lib->openDiscSource(res.discUid);
    EXPECT_EQ(src->readAudioSectors(0, kSectors), pcm_le);
}

TEST(DiscImporterTest, MultiFileCueNormalizesToTrackFilenames) {
    ScopedTempDir tmp("multifile_norm");
    const fs::path src_dir = tmp.path() / "src";
    const fs::path lib_dir = tmp.path() / "lib";
    fs::create_directories(src_dir);

    const auto pcm1 = make_pcm(4);
    const auto pcm2 = make_pcm(6);
    write_bytes(src_dir / "01 - Weird (Original) Name!!.bin", pcm1);
    write_bytes(src_dir / "02 - Another Long Track Name.bin", pcm2);
    const fs::path cue_path = src_dir / "my messy album sheet.cue";
    write_text(cue_path,
               "PERFORMER \"Multi Band\"\n"
               "TITLE \"Multi Album\"\n"
               "FILE \"01 - Weird (Original) Name!!.bin\" BINARY\n"
               "  TRACK 01 AUDIO\n"
               "    INDEX 01 00:00:00\n"
               "FILE \"02 - Another Long Track Name.bin\" BINARY\n"
               "  TRACK 02 AUDIO\n"
               "    INDEX 01 00:00:00\n");

    auto lib = LocalLibrary::create(lib_dir, "Multi Lib");
    DiscImporter importer;
    const ImportResult res = importer.importImage(*lib, ImportOptions{
        .descriptorPath = cue_path,
        .enrich = false,
    });

    const DiscRecord rec = lib->readDiscMeta(res.discUid);
    ASSERT_EQ(rec.formats.size(), 1U);
    EXPECT_EQ(rec.formats[0].descriptorFilename, "disc.cue");
    ASSERT_EQ(rec.formats[0].dataFiles.size(), 2U);
    EXPECT_EQ(rec.formats[0].dataFiles[0], "track01.bin");
    EXPECT_EQ(rec.formats[0].dataFiles[1], "track02.bin");

    auto cue_stream = lib->openDiscFileStream(res.discUid, "disc.cue");
    std::string imported_cue(static_cast<std::size_t>(cue_stream->size()), '\0');
    const std::size_t n = cue_stream->readAt(
        0, std::span<std::byte>(reinterpret_cast<std::byte*>(imported_cue.data()), imported_cue.size()));
    ASSERT_EQ(n, imported_cue.size());
    EXPECT_NE(imported_cue.find("FILE \"track01.bin\" BINARY"), std::string::npos);
    EXPECT_NE(imported_cue.find("FILE \"track02.bin\" BINARY"), std::string::npos);

    auto src = lib->openDiscSource(res.discUid);
    EXPECT_EQ(src->readAudioSectors(0, 4), pcm1);
    EXPECT_EQ(src->readAudioSectors(4, 6), pcm2);
}

TEST(DiscImporterTest, CanonicalizesRawImageExtensionToBin) {
    ScopedTempDir tmp("canonical_ext");
    const fs::path src_dir = tmp.path() / "src";
    const fs::path lib_dir = tmp.path() / "lib";
    fs::create_directories(src_dir);

    const auto pcm = make_pcm(4);
    write_bytes(src_dir / "RawDump.IMG", pcm);
    const fs::path cue_path = src_dir / "RawDump.CUE";
    write_text(cue_path,
               "PERFORMER \"Ext Band\"\n"
               "TITLE \"Ext Album\"\n"
               "FILE \"RawDump.IMG\" BINARY\n"
               "  TRACK 01 AUDIO\n"
               "    INDEX 01 00:00:00\n");

    auto lib = LocalLibrary::create(lib_dir, "Ext Lib");
    DiscImporter importer;
    const ImportResult res = importer.importImage(*lib, ImportOptions{
        .descriptorPath = cue_path,
        .enrich = false,
    });

    const DiscRecord rec = lib->readDiscMeta(res.discUid);
    ASSERT_EQ(rec.formats.size(), 1U);
    EXPECT_EQ(rec.formats[0].descriptorFilename, "disc.cue");
    ASSERT_EQ(rec.formats[0].dataFiles.size(), 1U);
    EXPECT_EQ(rec.formats[0].dataFiles[0], "disc.bin");

    auto src = lib->openDiscSource(res.discUid);
    EXPECT_EQ(src->readAudioSectors(0, 4), pcm);
}

TEST(DiscEnrichmentTest, EnrichmentCacheRoundTripsAndSkipsTransientFailures) {
    ScopedTempDir tmp("enrich_cache");
    const fs::path cache_root = tmp.path() / "cache";
    const std::string toc_sig = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

    // Miss before anything is saved.
    EXPECT_FALSE(load_enrichment_cache(toc_sig, cache_root).has_value());

    // Transient failure must NOT poison the cache.
    EnrichmentResult failed{};
    failed.warnings.push_back("MusicBrainz lookup skipped: HTTP 503");
    save_enrichment_cache(toc_sig, failed, cache_root);
    EXPECT_FALSE(load_enrichment_cache(toc_sig, cache_root).has_value());

    // Complete enrichment round-trips cleanly including artwork bytes.
    EnrichmentResult full{};
    full.musicBrainzReleaseId = "mbid-1234";
    full.wikipediaPageUrl = "https://en.wikipedia.org/wiki/Test";
    full.discMetadata.performer = "Cache Band";
    full.discMetadata.title = "Cache Album";
    full.discMetadata.releaseYear = 1999;
    full.trackMetadata.push_back({.trackNumber = 1, .title = "Cached Track"});
    full.editorialArticles.push_back({
        .sourceName = "Wikipedia",
        .sourceUrl = "https://en.wikipedia.org/wiki/Test",
        .language = "en",
        .text = "Cached summary.",
    });
    full.artworks.push_back({
        .role = ArtworkRole::FrontCover,
        .index = 0,
        .label = "Front Cover",
        .subtitle = "Cover Art Archive",
        .mimeType = "image/jpeg",
        .data = {std::byte{0xFF}, std::byte{0xD8}, std::byte{0xFF}, std::byte{0xE0}},
    });

    save_enrichment_cache(toc_sig, full, cache_root);
    const auto loaded = load_enrichment_cache(toc_sig, cache_root);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->musicBrainzReleaseId, "mbid-1234");
    EXPECT_EQ(loaded->discMetadata.performer, "Cache Band");
    EXPECT_EQ(loaded->discMetadata.title, "Cache Album");
    EXPECT_EQ(loaded->discMetadata.releaseYear, 1999);
    ASSERT_EQ(loaded->trackMetadata.size(), 1U);
    EXPECT_EQ(loaded->trackMetadata[0].title, "Cached Track");
    ASSERT_EQ(loaded->editorialArticles.size(), 1U);
    EXPECT_EQ(loaded->editorialArticles[0].text, "Cached summary.");
    ASSERT_EQ(loaded->artworks.size(), 1U);
    EXPECT_EQ(loaded->artworks[0].role, ArtworkRole::FrontCover);
    EXPECT_EQ(loaded->artworks[0].data, full.artworks[0].data);
}

TEST(DiscImporterTest, LoadsAndImportsAudioDirectoryWithoutCueAndIncludesCover) {
    ScopedTempDir tmp("audio_dir_import");
    const fs::path album_dir = tmp.path() / "My Audio Album";
    const fs::path lib_dir = tmp.path() / "lib";
    fs::create_directories(album_dir);

    auto write_wav = [](const fs::path& path, const std::vector<std::byte>& pcm) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        const std::uint32_t data_size = static_cast<std::uint32_t>(pcm.size());
        const std::uint32_t riff_size = 36U + data_size;
        auto w16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
        auto w32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
        out.write("RIFF", 4);
        w32(riff_size);
        out.write("WAVEfmt ", 8);
        w32(16);
        w16(1); // PCM
        w16(2); // stereo
        w32(44100);
        w32(44100 * 4);
        w16(4);
        w16(16);
        out.write("data", 4);
        w32(data_size);
        out.write(reinterpret_cast<const char*>(pcm.data()), static_cast<std::streamsize>(pcm.size()));
    };

    const auto pcm1 = make_pcm(4);
    const auto pcm2 = make_pcm(6);
    write_wav(album_dir / "01 First Track.wav", pcm1);
    write_wav(album_dir / "02 Second Track.wav", pcm2);
    // Add a valid cover image inside the directory (no .cue file present!).
#ifdef MYCDS_HAVE_GDK_PIXBUF
    const std::vector<std::byte> cover_bytes = make_png(16, 16, 0x0000FFFFU);
    write_bytes(album_dir / "cover.png", cover_bytes);
#endif

    // 1. Direct playback via open_image_source(directory) reconstructs virtual CUE.
    auto direct_src = mycds::open_image_source(album_dir.string());
    EXPECT_EQ(direct_src->getTracks().size(), 2U);
    EXPECT_EQ(direct_src->getDiscMetadata().title, "My Audio Album");
    EXPECT_EQ(direct_src->readAudioSectors(0, 4), pcm1);
    EXPECT_EQ(direct_src->readAudioSectors(4, 6), pcm2);

    // 2. Importing the directory generates disc.cue + track01.wav + track02.wav + cover.
    auto lib = LocalLibrary::create(lib_dir, "Dir Lib");
    DiscImporter importer;
    const ImportResult res = importer.importImage(*lib, ImportOptions{
        .descriptorPath = album_dir,
        .enrich = false,
        .enrichmentCacheRoot = tmp.path() / "enrich_cache",
    });

    const DiscRecord rec = lib->readDiscMeta(res.discUid);
    ASSERT_EQ(rec.formats.size(), 1U);
    EXPECT_EQ(rec.formats[0].descriptorFilename, "disc.cue");
    ASSERT_EQ(rec.formats[0].dataFiles.size(), 2U);
    EXPECT_EQ(rec.formats[0].dataFiles[0], "track01.wav");
    EXPECT_EQ(rec.formats[0].dataFiles[1], "track02.wav");
    EXPECT_EQ(rec.formats[0].encoding, AudioEncoding::Wav);
#ifdef MYCDS_HAVE_GDK_PIXBUF
    EXPECT_EQ(res.artworkCount, 1U);
#endif

    auto lib_src = lib->openDiscSource(res.discUid);
    EXPECT_EQ(lib_src->readAudioSectors(0, 4), pcm1);
    EXPECT_EQ(lib_src->readAudioSectors(4, 6), pcm2);
}

#ifdef MYCDS_HAVE_GDK_PIXBUF
TEST(DiscEnrichmentTest, HigherResolutionRemoteCoverReplacesLocalAndSurvivesImport) {
    ScopedTempDir tmp("remote_cover_upgrade");
    const fs::path src_dir = tmp.path() / "src";
    fs::create_directories(src_dir);

    constexpr std::size_t kSectors = 8;
    write_bytes(src_dir / "album.bin", make_pcm(kSectors));
    const fs::path cue_path = src_dir / "album.cue";
    write_text(cue_path,
               "PERFORMER \"Upgrade Band\"\n"
               "TITLE \"Upgrade Album\"\n"
               "FILE \"album.bin\" BINARY\n"
               "  TRACK 01 AUDIO\n"
               "    INDEX 01 00:00:00\n");

    const auto low_res_local = make_png(200, 200, 0xFF0000FFU);
    const auto high_res_remote = make_png(600, 600, 0x00FF00FFU);
    write_bytes(src_dir / "cover.png", low_res_local);

    auto http = std::make_shared<MockHttpClient>();
    http->responses["musicbrainz.org/ws/2/discid/"] = HttpResponse{
        .statusCode = 200,
        .contentType = "application/json",
        .body = to_bytes(
            R"({"releases":[{"id":"mbid-up","title":"Upgrade Album","artist-credit":[{"name":"Upgrade Band"}],"media":[{"tracks":[{"position":1,"title":"One"}]}]}]})"),
    };
    http->responses["coverartarchive.org/release/mbid-up"] = HttpResponse{
        .statusCode = 200,
        .contentType = "application/json",
        .body = to_bytes(
            R"({"images":[{"front":true,"image":"https://example.test/hi.png"}]})"),
    };
    http->responses["example.test/hi.png"] = HttpResponse{
        .statusCode = 200,
        .contentType = "image/png",
        .body = high_res_remote,
    };

    auto pipeline = std::make_shared<DiscEnrichmentPipeline>(
        http, std::make_shared<SilentCddbTransport>());
    DiscImporter importer(pipeline);
    auto lib = LocalLibrary::create(tmp.path() / "lib", "Upgrade Lib");
    const ImportResult res = importer.importImage(*lib, ImportOptions{
        .descriptorPath = cue_path,
        .enrich = true,
        .enrichmentCacheRoot = tmp.path() / "enrich_cache",
    });

    EXPECT_EQ(res.artworkCount, 1U);
    const auto images = lib->readDiscImages(res.discUid, ArtworkQuery{
        .role = ArtworkRole::FrontCover,
        .variant = ArtworkVariant::Original,
    });
    ASSERT_EQ(images.size(), 1U);
    EXPECT_EQ(images[0].descriptor.width, 600U);
    EXPECT_EQ(images[0].descriptor.height, 600U);
    EXPECT_EQ(images[0].descriptor.subtitle, "Cover Art Archive");

    // Helper sanity check: equal or lower resolution does NOT replace existing.
    EXPECT_TRUE(is_higher_quality_image(high_res_remote, low_res_local));
    EXPECT_FALSE(is_higher_quality_image(low_res_local, high_res_remote));
    EXPECT_FALSE(is_higher_quality_image(low_res_local, low_res_local));
}

TEST(DiscEnrichmentTest, ScansCommonArtworkSubdirectoriesCaseInsensitively) {
    ScopedTempDir tmp("art_subdirs");
    const fs::path album_dir = tmp.path() / "album";
    const fs::path images_dir = album_dir / "Images";
    fs::create_directories(images_dir);

    write_bytes(images_dir / "cover.png", make_png(32, 32, 0x112233FFU));
    write_bytes(images_dir / "inlay.png", make_png(32, 32, 0x445566FFU));
    write_bytes(images_dir / "cd.png", make_png(32, 32, 0x778899FFU));
    write_bytes(images_dir / "booklet4.png", make_png(32, 32, 0xAABBCCFFU));
    write_bytes(images_dir / "matrix.png", make_png(32, 32, 0xDDEEFF00U));

    const auto assets = scan_local_companion_assets(album_dir);
    EXPECT_EQ(assets.artworks.size(), 5U);
}
#endif

} // namespace
} // namespace mycds::library
