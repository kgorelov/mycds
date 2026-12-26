#include "domain/audio_format.hpp"
#include "gui/cd_display_model.h"
#include "gui/eject_menu_state.h"
#include "gui/state/gui_session_state.h"
#include "library/disc_enrichment.hpp"
#include "library/disc_identity.hpp"
#include "library/disc_importer.hpp"
#include "library/library_manager.hpp"
#include "library/local_library.hpp"
#include "library/mock_library.hpp"
#include "source/image_source.hpp"

#include <chrono>
#include <cstdlib>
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
    saved.libraries = std::vector<ConfiguredLibrary>{
        {.library_id = "lib-uuid-1", .type = mycds::library::LibraryType::LocalFilesystem, .path = "/mnt/hdd1/MyCDs", .display_name = "Main HDD", .enabled = true, .import_enabled = true},
        {.library_id = "lib-uuid-2", .type = mycds::library::LibraryType::LocalFilesystem, .path = "/mnt/usb/Travel", .display_name = "Travel SSD", .enabled = false, .import_enabled = false},
        {.library_id = "00000000-0000-4000-8000-000000000001", .type = mycds::library::LibraryType::Mock, .path = "", .display_name = "My Mock", .enabled = false, .import_enabled = false},
    };
    ASSERT_TRUE(save_app_settings(cfg_path, saved));

    const AppSettings loaded = load_app_settings(cfg_path);
    ASSERT_TRUE(loaded.libraries.has_value());
    EXPECT_EQ(loaded.active_library_id, "lib-uuid-2");
    ASSERT_EQ(loaded.libraries->size(), 3U);
    EXPECT_EQ((*loaded.libraries)[0].library_id, "lib-uuid-1");
    EXPECT_EQ((*loaded.libraries)[0].type, mycds::library::LibraryType::LocalFilesystem);
    EXPECT_EQ((*loaded.libraries)[0].path, "/mnt/hdd1/MyCDs");
    EXPECT_EQ((*loaded.libraries)[0].display_name, "Main HDD");
    EXPECT_TRUE((*loaded.libraries)[0].enabled);
    EXPECT_TRUE((*loaded.libraries)[0].import_enabled);
    EXPECT_EQ((*loaded.libraries)[1].library_id, "lib-uuid-2");
    EXPECT_EQ((*loaded.libraries)[1].type, mycds::library::LibraryType::LocalFilesystem);
    EXPECT_FALSE((*loaded.libraries)[1].enabled);
    EXPECT_FALSE((*loaded.libraries)[1].import_enabled);
    EXPECT_EQ((*loaded.libraries)[2].library_id, "00000000-0000-4000-8000-000000000001");
    EXPECT_EQ((*loaded.libraries)[2].type, mycds::library::LibraryType::Mock);
    EXPECT_EQ((*loaded.libraries)[2].display_name, "My Mock");
    EXPECT_FALSE((*loaded.libraries)[2].enabled);
    EXPECT_FALSE((*loaded.libraries)[2].import_enabled);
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
    settings.libraries = std::vector<ConfiguredLibrary>{
        {.library_id = lib_id, .path = lib_root.string(), .display_name = "Disabled Shelf", .enabled = false},
    };
    session.load_configured_libraries_from_settings(settings);
    const auto* loaded = session.library_screen.manager.findById(lib_id);
    ASSERT_NE(loaded, nullptr);
    EXPECT_FALSE(loaded->config.enabled);
    EXPECT_NE(session.library_screen.selected_library_id, lib_id);
}

TEST(LibraryPhase6Test, MockLibraryBehavesUniformlyAddRemoveDisableAndPersist) {
    ScopedTempDir tmp("mock_uniform");
    const fs::path cfg_path = tmp.path() / "settings.json";
    mycds::PlaybackControllerConfig cfg{};
    cfg.audioConfig.preferredDriver = "dummy";

    // Add two mock libraries, disable one, rename the other, and export settings.
    std::string mock1_id;
    std::string mock2_id;
    {
        GuiSessionState session(cfg);
        session.library_screen.manager.clear();
        auto& m1 = session.library_screen.manager.addMockLibrary("Mock Alpha", {}, true);
        mock1_id = m1.config.libraryId;
        EXPECT_EQ(m1.config.type, mycds::library::LibraryType::Mock);
        EXPECT_TRUE(m1.isMock);

        auto& m2 = session.library_screen.manager.addMockLibrary("Mock Beta", {}, false);
        mock2_id = m2.config.libraryId;
        EXPECT_NE(mock1_id, mock2_id);

        session.library_screen.manager.renameLibrary(mock1_id, "Mock Alpha Renamed");
        session.select_managed_library(mock1_id);
        EXPECT_EQ(session.library_screen.catalog.library_name(), "Mock Alpha Renamed");

        AppSettings saved{};
        session.sync_configured_libraries_to_settings(saved);
        ASSERT_TRUE(saved.libraries.has_value());
        ASSERT_EQ(saved.libraries->size(), 2U);
        ASSERT_TRUE(save_app_settings(cfg_path, saved));
    }

    // Reload preserves both mock libraries, their names, and enabled flags.
    {
        const AppSettings loaded = load_app_settings(cfg_path);
        GuiSessionState session(cfg);
        session.load_configured_libraries_from_settings(loaded);
        ASSERT_EQ(session.library_screen.manager.libraries().size(), 2U);

        const auto* m1 = session.library_screen.manager.findById(mock1_id);
        const auto* m2 = session.library_screen.manager.findById(mock2_id);
        ASSERT_NE(m1, nullptr);
        ASSERT_NE(m2, nullptr);
        EXPECT_EQ(m1->config.displayName, "Mock Alpha Renamed");
        EXPECT_TRUE(m1->config.enabled);
        EXPECT_FALSE(m2->config.enabled);
        EXPECT_EQ(session.library_screen.selected_library_id, mock1_id);

        // Removing all libraries persists as an empty authoritative list.
        session.library_screen.manager.removeLibrary(mock1_id);
        session.library_screen.manager.removeLibrary(mock2_id);
        session.select_managed_library("");
        AppSettings empty_saved{};
        session.sync_configured_libraries_to_settings(empty_saved);
        ASSERT_TRUE(save_app_settings(cfg_path, empty_saved));
    }

    // Restart with empty configured libraries stays empty (default mock is NOT re-injected).
    {
        const AppSettings reloaded = load_app_settings(cfg_path);
        ASSERT_TRUE(reloaded.libraries.has_value());
        EXPECT_TRUE(reloaded.libraries->empty());

        GuiSessionState session(cfg);
        session.load_configured_libraries_from_settings(reloaded);
        EXPECT_TRUE(session.library_screen.manager.libraries().empty());
        EXPECT_TRUE(session.library_screen.selected_library_id.empty());
        EXPECT_TRUE(session.library_screen.catalog.entries().empty());
    }
}

TEST(LibraryPhase6Test, ImportTargetLibrariesRespectImportEnabledOnlineAndMock) {
    ScopedTempDir tmp("import_targets");
    const fs::path cache_root = tmp.path() / "cache";
    const fs::path lib1_root = tmp.path() / "lib1";
    const fs::path lib2_root = tmp.path() / "lib2";
    const fs::path lib3_root = tmp.path() / "lib3";
    const fs::path lib4_root = tmp.path() / "lib4";
    const fs::path lib4_moved = tmp.path() / "lib4_unmounted";

    mycds::library::LibraryManager manager(cache_root);
    // Mock library with importEnabled=true must still be excluded.
    (void)manager.addMockLibrary("Mock Lib", {}, true, true);

    const std::string id1 =
        manager.addOrOpenLocalLibrary(lib1_root, "Target 1", true, {}, true, true).config.libraryId;
    const std::string id2 =
        manager.addOrOpenLocalLibrary(lib2_root, "Not Import", true, {}, true, false).config.libraryId;
    const std::string id3 =
        manager.addOrOpenLocalLibrary(lib3_root, "Disabled Import", true, {}, false, true).config.libraryId;
    const std::string id4 =
        manager.addOrOpenLocalLibrary(lib4_root, "Offline Import", true, {}, true, true).config.libraryId;

    // Unmount lib4.
    fs::rename(lib4_root, lib4_moved);
    manager.refreshOnlineStatus();

    const auto targets = manager.importTargetLibraries();
    ASSERT_EQ(targets.size(), 1U);
    EXPECT_EQ(targets[0]->config.libraryId, id1);

    // Enable import on lib2 -> both id1 and id2 are targeted.
    EXPECT_TRUE(manager.setLibraryImportEnabled(id2, true));
    EXPECT_FALSE(manager.setLibraryImportEnabled("missing-id", true));
    const auto updated_targets = manager.importTargetLibraries();
    ASSERT_EQ(updated_targets.size(), 2U);
    EXPECT_EQ(updated_targets[0]->config.libraryId, id1);
    EXPECT_EQ(updated_targets[1]->config.libraryId, id2);

    // Re-enabling id3 adds it to targets as well.
    EXPECT_TRUE(manager.setLibraryEnabled(id3, true));
    EXPECT_EQ(manager.importTargetLibraries().size(), 3U);

    // Remounting id4 adds it too.
    fs::rename(lib4_moved, lib4_root);
    manager.refreshOnlineStatus();
    const auto all_targets = manager.importTargetLibraries();
    ASSERT_EQ(all_targets.size(), 4U);
    EXPECT_EQ(all_targets[3]->config.libraryId, id4);
}

TEST(LibraryPhase6Test, RecordImportRunsAsyncDrivesRedCounterAndDisablesWhenAlreadyImported) {
    ScopedTempDir tmp("record_import");
    const fs::path lib_root = tmp.path() / "lib";
    const fs::path src_dir = tmp.path() / "src";
    write_cue_image(src_dir, "rec_alb", "Rec Artist", "Rec Album", 24);
    const fs::path cue_path = src_dir / "rec_alb.cue";

    mycds::PlaybackControllerConfig cfg{};
    cfg.audioConfig.preferredDriver = "dummy";
    GuiSessionState session(cfg);
    session.library_screen.manager.clear();
    const std::string lib_id =
        session.library_screen.manager.addOrOpenLocalLibrary(lib_root, "Rec Lib", true, {}, true, true)
            .config.libraryId;
    session.select_managed_library(lib_id);

    // Before loading any image, Record is disabled.
    std::string reason;
    EXPECT_FALSE(session.can_record_current_disc(&reason));

    // Triggering import from Image/File loads the image, closes eject menu, and enters recording mode.
    session.model.open_eject_menu();
    ASSERT_TRUE(session.start_record_import(cue_path, true));
    EXPECT_FALSE(session.model.is_eject_menu_open());
    EXPECT_TRUE(session.model.is_recording());
    EXPECT_TRUE(session.model.is_recording_external());
    EXPECT_TRUE(session.is_record_import_active());

    // Poll until background import finishes.
    for (int i = 0; i < 400 && session.is_record_import_active(); ++i) {
        session.poll_record_import();
        session.model.update(0.016);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_FALSE(session.is_record_import_active());
    EXPECT_FALSE(session.model.is_recording());
    EXPECT_FALSE(session.image_screen.import_status_is_error) << session.image_screen.import_status;
    EXPECT_EQ(session.library_screen.catalog.entries().size(), 1U);

    // Now that the disc is in all import libraries, Record must be disabled!
    EXPECT_FALSE(session.can_record_current_disc(&reason));
    EXPECT_NE(reason.find("Already in"), std::string::npos) << reason;
}

TEST(LibraryPhase6Test, ExternalRecordingProgressScansAcrossTracks) {
    mycds::PlaybackControllerConfig cfg{};
    cfg.audioConfig.preferredDriver = "dummy";
    CdDisplayModel model(cfg);
    model.load_disc("Scan Artist", "Scan Album", {
        {.number = 1, .duration_seconds = 100, .title = "T1"},
        {.number = 2, .duration_seconds = 100, .title = "T2"},
    });

    model.start_recording_external();
    EXPECT_TRUE(model.is_recording());
    EXPECT_TRUE(model.is_recording_external());

    model.set_recording_progress(0.0);
    EXPECT_EQ(model.current_track_number(), 1);
    EXPECT_NEAR(model.track_elapsed_seconds(), 0.0, 0.01);

    model.set_recording_progress(0.25);
    EXPECT_EQ(model.current_track_number(), 1);
    EXPECT_NEAR(model.track_elapsed_seconds(), 50.0, 0.01);

    model.set_recording_progress(0.75);
    EXPECT_EQ(model.current_track_number(), 2);
    EXPECT_NEAR(model.track_elapsed_seconds(), 50.0, 0.01);

    model.finish_recording_external();
    EXPECT_FALSE(model.is_recording());
    EXPECT_EQ(model.current_track_number(), 1);
    EXPECT_NEAR(model.track_elapsed_seconds(), 0.0, 0.01);
}

TEST(LibraryPhase6Test, AllLibrariesViewPreservesOwningLibraryIdPerEntry) {
    ScopedTempDir tmp("all_libs_owner");
    const fs::path lib_root = tmp.path() / "local_lib";
    const fs::path src_dir = tmp.path() / "src";
    write_cue_image(src_dir, "alb_own", "Own Artist", "Own Album", 16);

    mycds::PlaybackControllerConfig cfg{};
    cfg.audioConfig.preferredDriver = "dummy";
    GuiSessionState session(cfg);
    const std::string mock_id = session.library_screen.selected_library_id;
    const std::string local_id =
        session.library_screen.manager.addOrOpenLocalLibrary(lib_root, "Local Shelf", true, {}, true, false)
            .config.libraryId;
    {
        auto* managed = session.library_screen.manager.findById(local_id);
        ASSERT_NE(managed, nullptr);
        mycds::library::DiscImporter importer;
        (void)importer.importImage(*managed->library, mycds::library::ImportOptions{
            .descriptorPath = src_dir / "alb_own.cue",
            .enrich = false,
        });
    }

    session.select_managed_library("__all__");
    EXPECT_EQ(session.library_screen.selected_library_id, "__all__");
    EXPECT_EQ(session.library_screen.catalog.entries().size(), 8U);

    const auto* local_entry =
        session.library_screen.catalog.find_by_album("Own Artist", "Own Album");
    ASSERT_NE(local_entry, nullptr);
    EXPECT_EQ(local_entry->libraryId, local_id);

    const auto* mock_entry =
        session.library_screen.catalog.find_by_album("Pink Floyd", "The Dark Side of the Moon");
    ASSERT_NE(mock_entry, nullptr);
    EXPECT_EQ(mock_entry->libraryId, mock_id);
}

TEST(LibraryPhase6Test, CachedEnrichmentWithoutArtworkStillLoadsLocalSubdirCoverAndClearsStaleUid) {
    ScopedTempDir tmp("cache_local_art");
    const fs::path album_dir = tmp.path() / "Артист - Альбом (2012)";
    const fs::path images_dir = album_dir / "images";
    const fs::path cache_home = tmp.path() / "xdg_cache";
    fs::create_directories(images_dir);
    fs::create_directories(cache_home);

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
        w16(1);
        w16(2);
        w32(44100);
        w32(44100 * 4);
        w16(4);
        w16(16);
        out.write("data", 4);
        w32(data_size);
        out.write(reinterpret_cast<const char*>(pcm.data()), static_cast<std::streamsize>(pcm.size()));
    };

    write_wav(album_dir / "01 Track.wav", make_pcm(8));
    const std::vector<std::byte> cover_bytes = {
        std::byte{0x89}, std::byte{'P'}, std::byte{'N'}, std::byte{'G'},
        std::byte{0x0D}, std::byte{0x0A}, std::byte{0x1A}, std::byte{0x0A},
    };
    {
        std::ofstream out(images_dir / "cover.png", std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(cover_bytes.data()),
                  static_cast<std::streamsize>(cover_bytes.size()));
    }

    const char* prev_xdg_raw = std::getenv("XDG_CACHE_HOME");
    const bool had_prev_xdg = (prev_xdg_raw != nullptr);
    const std::string prev_xdg = had_prev_xdg ? prev_xdg_raw : "";
    ::setenv("XDG_CACHE_HOME", cache_home.c_str(), 1);
    struct EnvRestore {
        bool had_prev;
        std::string prev;
        ~EnvRestore() {
            if (had_prev) {
                ::setenv("XDG_CACHE_HOME", prev.c_str(), 1);
            } else {
                ::unsetenv("XDG_CACHE_HOME");
            }
        }
    } restore{had_prev_xdg, prev_xdg};

    mycds::PlaybackControllerConfig cfg{};
    cfg.audioConfig.preferredDriver = "dummy";
    GuiSessionState session(cfg);
    session.library_screen.manager.clear();
    session.library_screen.active_disc_uid = "stale-library-disc-uid";

    auto src = mycds::open_image_source(album_dir.string());
    std::string err;
    ASSERT_TRUE(session.model.open_disc_source(std::move(src), &err)) << err;
    const std::string toc_sig = mycds::library::compute_toc_signature(
        session.model.disc_layout().discInfo,
        session.model.disc_layout().tracks);

    // Pre-populate a complete cache entry with NO artwork (reproduces the stale
    // cache hit that previously blocked images/cover.* discovery).
    mycds::library::EnrichmentResult empty_art_cached{};
    empty_art_cached.discMetadata.performer = "Cached Band";
    empty_art_cached.discMetadata.title = "Cached Album";
    mycds::library::save_enrichment_cache(toc_sig, empty_art_cached);

    session.poll_background_enrichment();

    EXPECT_TRUE(session.library_screen.active_disc_uid.empty());
    ASSERT_TRUE(session.cached_enrichment_ != nullptr);
    ASSERT_EQ(session.cached_enrichment_->artworks.size(), 1U);
    EXPECT_EQ(session.cached_enrichment_->artworks[0].role, mycds::library::ArtworkRole::FrontCover);
    EXPECT_EQ(session.cached_enrichment_->artworks[0].data, cover_bytes);
    EXPECT_EQ(session.model.cloud_status(), CloudStatus::Succeeded);
    EXPECT_FALSE(session.is_enrichment_active());
}

} // namespace
} // namespace mycds::gui
