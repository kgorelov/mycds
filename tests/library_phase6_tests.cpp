#include "domain/audio_format.hpp"
#include "gui/cd_display_model.h"
#include "gui/eject_menu_state.h"
#include "gui/state/gui_session_state.h"
#include "library/disc_importer.hpp"
#include "library/library_manager.hpp"
#include "library/local_library.hpp"
#include "library/mock_library.hpp"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#include <gtest/gtest.h>

namespace mycds::gui {
namespace {

namespace fs = std::filesystem;

class ScopedTempDir {
public:
    explicit ScopedTempDir(const std::string& label) {
        path_ = fs::temp_directory_path() /
                ("mycds_lib_p6_" + label + "_" + std::to_string(static_cast<long>(::getpid())) +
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

std::vector<std::byte> make_pcm(std::size_t sectors) {
    const std::size_t samples = sectors * mycds::AudioFormat::kFramesPerSector * mycds::AudioFormat::kChannels;
    std::vector<std::byte> out(samples * 2U);
    for (std::size_t i = 0; i < samples; ++i) {
        const std::int16_t s = static_cast<std::int16_t>(((i * 53U) % 12000U) - 6000);
        out[i * 2U] = static_cast<std::byte>(s & 0xFF);
        out[i * 2U + 1U] = static_cast<std::byte>((s >> 8) & 0xFF);
    }
    return out;
}

void write_cue_image(
    const fs::path& dir,
    const std::string& stem,
    const std::string& artist,
    const std::string& album,
    std::size_t sectors) {
    fs::create_directories(dir);
    const auto pcm = make_pcm(sectors);
    {
        std::ofstream bin(dir / (stem + ".bin"), std::ios::binary | std::ios::trunc);
        bin.write(reinterpret_cast<const char*>(pcm.data()), static_cast<std::streamsize>(pcm.size()));
    }
    {
        std::ofstream cue(dir / (stem + ".cue"), std::ios::binary | std::ios::trunc);
        cue << "PERFORMER \"" << artist << "\"\n"
            << "TITLE \"" << album << "\"\n"
            << "FILE \"" << stem << ".bin\" BINARY\n"
            << "  TRACK 01 AUDIO\n"
            << "    TITLE \"" << album << " Track 1\"\n"
            << "    INDEX 01 00:00:00\n"
            << "  TRACK 02 AUDIO\n"
            << "    TITLE \"" << album << " Track 2\"\n"
            << "    INDEX 01 " << mycds::sectors_to_msf(static_cast<std::int64_t>(sectors / 2U)) << "\n";
    }
}

TEST(LibraryPhase6Test, AppSettingsRoundTripsConfiguredLibraries) {
    ScopedTempDir tmp("settings");
    const fs::path cfg_path = tmp.path() / "settings.json";

    AppSettings saved{};
    saved.active_library_id = "lib-uuid-2";
    saved.libraries = {
        {.library_id = "lib-uuid-1", .path = "/mnt/hdd1/MyCDs", .display_name = "Main HDD", .enabled = true},
        {.library_id = "lib-uuid-2", .path = "/mnt/usb/Travel", .display_name = "Travel SSD", .enabled = false},
    };
    ASSERT_TRUE(save_app_settings(cfg_path, saved));

    const AppSettings loaded = load_app_settings(cfg_path);
    EXPECT_EQ(loaded.active_library_id, "lib-uuid-2");
    ASSERT_EQ(loaded.libraries.size(), 2U);
    EXPECT_EQ(loaded.libraries[0].library_id, "lib-uuid-1");
    EXPECT_EQ(loaded.libraries[0].path, "/mnt/hdd1/MyCDs");
    EXPECT_EQ(loaded.libraries[0].display_name, "Main HDD");
    EXPECT_TRUE(loaded.libraries[0].enabled);
    EXPECT_EQ(loaded.libraries[1].library_id, "lib-uuid-2");
    EXPECT_FALSE(loaded.libraries[1].enabled);
}

TEST(LibraryPhase6Test, LibraryManagerHandlesOfflineDriveFallbackAndAggregation) {
    ScopedTempDir tmp("manager");
    const fs::path cache_root = tmp.path() / "cache";
    const fs::path lib_root = tmp.path() / "external_hdd";
    const fs::path moved_root = tmp.path() / "external_hdd_unmounted";
    const fs::path src_dir = tmp.path() / "src";

    write_cue_image(src_dir, "alb1", "Artist One", "Album One", 16);
    {
        auto local = mycds::library::LocalLibrary::create(lib_root, "External HDD");
        mycds::library::DiscImporter importer;
        (void)importer.importImage(*local, mycds::library::ImportOptions{
            .descriptorPath = src_dir / "alb1.cue",
            .enrich = false,
        });
    }

    mycds::library::LibraryManager manager(cache_root);
    auto mock = mycds::library::create_default_mock_library();
    manager.registerLibraryInstance(mock, true);
    auto& managed_local = manager.addOrOpenLocalLibrary(lib_root, "External HDD", false);
    const std::string local_id = managed_local.config.libraryId;

    // Initial sync populates local metadata cache.
    const auto online_sync = manager.syncLibrary(local_id);
    EXPECT_FALSE(online_sync.fromOfflineFallback);
    EXPECT_EQ(online_sync.snapshot.discs.size(), 1U);

    // Aggregated snapshot contains 7 mock + 1 local = 8 discs.
    const auto agg = manager.buildAggregatedSnapshot();
    EXPECT_EQ(agg.discs.size(), 8U);

    // Simulate unmounting the external HDD.
    fs::rename(lib_root, moved_root);
    manager.refreshOnlineStatus();
    EXPECT_FALSE(manager.findById(local_id)->online);

    // Offline sync still serves cached metadata cleanly!
    const auto offline_sync = manager.syncLibrary(local_id);
    EXPECT_TRUE(offline_sync.fromOfflineFallback);
    EXPECT_FALSE(offline_sync.snapshot.libraryInfo.online);
    EXPECT_EQ(offline_sync.snapshot.discs.size(), 1U);

    // Remount drive and confirm recovery.
    fs::rename(moved_root, lib_root);
    manager.refreshOnlineStatus();
    EXPECT_TRUE(manager.findById(local_id)->online);
}

TEST(LibraryPhase6Test, CrossDiscPlaylistQueuePlaybackAcrossLocalLibrary) {
    ScopedTempDir tmp("queue");
    const fs::path lib_root = tmp.path() / "lib";
    const fs::path src_a = tmp.path() / "src_a";
    const fs::path src_b = tmp.path() / "src_b";
    write_cue_image(src_a, "disc_a", "Band A", "Album A", 32);
    write_cue_image(src_b, "disc_b", "Band B", "Album B", 36);

    auto local = std::shared_ptr<mycds::library::LocalLibrary>(
        mycds::library::LocalLibrary::create(lib_root, "Queue Test Lib").release());
    mycds::library::DiscImporter importer;
    const auto res_a = importer.importImage(*local, mycds::library::ImportOptions{
        .descriptorPath = src_a / "disc_a.cue",
        .enrich = false,
    });
    const auto res_b = importer.importImage(*local, mycds::library::ImportOptions{
        .descriptorPath = src_b / "disc_b.cue",
        .enrich = false,
    });

    // Save a cross-disc playlist into the library.
    mycds::library::Playlist pl{};
    pl.summary.name = "Cross Disc Mix";
    pl.items = {
        {res_a.discUid, 2, "Album A Track 2", "Band A", "Album A", 0},
        {res_b.discUid, 1, "Album B Track 1", "Band B", "Album B", 0},
    };
    const auto tx = local->beginTransaction();
    const std::string pl_id = local->putPlaylist(tx, pl);
    (void)local->commitTransaction(tx);
    const auto loaded_pl = local->readPlaylist(pl_id);

    // Use SDL dummy audio driver for deterministic headless playback.
    mycds::PlaybackControllerConfig cfg{};
    cfg.audioConfig.preferredDriver = "dummy";
    CdDisplayModel model(cfg);

    auto wait_for_open = [&]() {
        for (int i = 0; i < 200; ++i) {
            model.update(0.016);
            if (!model.is_loading_disc()) {
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    };

    model.load_playlist_queue(local, loaded_pl, false);
    ASSERT_TRUE(model.has_active_queue());
    EXPECT_EQ(model.active_queue().size(), 2U);
    EXPECT_EQ(model.active_queue_index(), 0U);
    wait_for_open();
    EXPECT_TRUE(model.has_real_source());
    EXPECT_EQ(model.album_title(), "Album A");
    EXPECT_EQ(model.current_track_number(), 2);

    // Advance seamlessly to Disc B Track 1.
    EXPECT_TRUE(model.advance_queue_next());
    EXPECT_EQ(model.active_queue_index(), 1U);
    wait_for_open();
    EXPECT_TRUE(model.has_real_source());
    EXPECT_EQ(model.album_title(), "Album B");
    EXPECT_EQ(model.current_track_number(), 1);

    // Past the end clears the queue cleanly.
    EXPECT_FALSE(model.advance_queue_next());
    EXPECT_FALSE(model.has_active_queue());
}

TEST(LibraryPhase6Test, InspectLocalLibraryPathClassifiesAllStates) {
    ScopedTempDir tmp("inspect");

    // Does not exist
    const auto missing = mycds::library::inspect_local_library_path(tmp.path() / "missing");
    EXPECT_EQ(missing.status, mycds::library::LocalLibraryPathStatus::DoesNotExist);

    // Not a directory (regular file)
    const fs::path regular_file = tmp.path() / "notes.txt";
    {
        std::ofstream f(regular_file);
        f << "hello\n";
    }
    const auto not_dir = mycds::library::inspect_local_library_path(regular_file);
    EXPECT_EQ(not_dir.status, mycds::library::LocalLibraryPathStatus::NotADirectory);

    // Empty directory
    const fs::path empty_dir = tmp.path() / "empty";
    fs::create_directories(empty_dir);
    const auto empty = mycds::library::inspect_local_library_path(empty_dir);
    EXPECT_EQ(empty.status, mycds::library::LocalLibraryPathStatus::EmptyDirectory);

    // Non-empty non-library directory
    const fs::path other_dir = tmp.path() / "other";
    fs::create_directories(other_dir);
    {
        std::ofstream f(other_dir / "file.bin");
        f << "data";
    }
    const auto other = mycds::library::inspect_local_library_path(other_dir);
    EXPECT_EQ(other.status, mycds::library::LocalLibraryPathStatus::NonEmptyOtherDirectory);

    // Valid existing library
    const fs::path lib_dir = tmp.path() / "valid_lib";
    std::string created_id;
    {
        auto created = mycds::library::LocalLibrary::create(lib_dir, "Shelf One");
        created_id = created->getLibraryInfo().libraryId;
    }
    const auto existing = mycds::library::inspect_local_library_path(lib_dir);
    EXPECT_EQ(existing.status, mycds::library::LocalLibraryPathStatus::ExistingLibrary);
    EXPECT_EQ(existing.existingLibraryId, created_id);
    EXPECT_EQ(existing.existingDisplayName, "Shelf One");

    // Corrupt .mycds/library.json
    const fs::path corrupt_dir = tmp.path() / "corrupt_lib";
    fs::create_directories(corrupt_dir / ".mycds");
    {
        std::ofstream f(corrupt_dir / ".mycds" / "library.json");
        f << "{not valid json";
    }
    const auto corrupt = mycds::library::inspect_local_library_path(corrupt_dir);
    EXPECT_EQ(corrupt.status, mycds::library::LocalLibraryPathStatus::NonEmptyOtherDirectory);
}

TEST(LibraryPhase6Test, ManagerEnableDisableRenameAndDisabledStartup) {
    ScopedTempDir tmp("enable_disable");
    const fs::path cache_root = tmp.path() / "cache";
    const fs::path lib_root = tmp.path() / "lib_a";
    const fs::path src_dir = tmp.path() / "src";
    write_cue_image(src_dir, "alb_ed", "ED Artist", "ED Album", 16);

    std::string lib_id;
    {
        auto local = mycds::library::LocalLibrary::create(lib_root, "Original Name");
        lib_id = local->getLibraryInfo().libraryId;
        mycds::library::DiscImporter importer;
        (void)importer.importImage(*local, mycds::library::ImportOptions{
            .descriptorPath = src_dir / "alb_ed.cue",
            .enrich = false,
        });
    }

    mycds::library::LibraryManager manager(cache_root);
    auto mock = mycds::library::create_default_mock_library();
    manager.registerLibraryInstance(mock, true);
    auto& managed = manager.addOrOpenLocalLibrary(lib_root, "Original Name", false, lib_id, true);
    ASSERT_TRUE(managed.config.enabled);

    EXPECT_TRUE(manager.renameLibrary(lib_id, "Renamed Shelf"));
    EXPECT_EQ(manager.findById(lib_id)->config.displayName, "Renamed Shelf");

    EXPECT_EQ(manager.buildAggregatedSnapshot().discs.size(), 8U);

    EXPECT_TRUE(manager.setLibraryEnabled(lib_id, false));
    EXPECT_FALSE(manager.findById(lib_id)->config.enabled);
    // Disabled library is excluded from aggregated snapshot.
    EXPECT_EQ(manager.buildAggregatedSnapshot().discs.size(), 7U);

    EXPECT_FALSE(manager.setLibraryEnabled("non-existent-id", true));
    EXPECT_FALSE(manager.renameLibrary("non-existent-id", "Nope"));

    // Startup loading keeps disabled library registered without activating it.
    mycds::PlaybackControllerConfig cfg{};
    cfg.audioConfig.preferredDriver = "dummy";
    GuiSessionState session(cfg);
    AppSettings settings{};
    settings.active_library_id = lib_id;
    settings.libraries = {
        {.library_id = lib_id, .path = lib_root.string(), .display_name = "Disabled Shelf", .enabled = false},
    };
    session.load_configured_libraries_from_settings(settings);
    const auto* loaded = session.library_screen.manager.findById(lib_id);
    ASSERT_NE(loaded, nullptr);
    EXPECT_FALSE(loaded->config.enabled);
    EXPECT_NE(session.library_screen.selected_library_id, lib_id);
}

} // namespace
} // namespace mycds::gui
