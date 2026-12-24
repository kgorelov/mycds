#pragma once

#include "library/library.hpp"
#include "library/library_metadata_cache.hpp"
#include "library/library_types.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace mycds::library {

struct ManagedLibraryConfig {
    std::string libraryId{};
    LibraryType type{LibraryType::LocalFilesystem};
    std::string path{};
    std::string displayName{};
    bool enabled{true};
    bool importEnabled{false};
};

struct ManagedLibrary {
    ManagedLibraryConfig config{};
    bool online{false};
    bool isMock{false};
    std::shared_ptr<ILibrary> library{};
    std::shared_ptr<LibraryMetadataCache> cache{};
};

/// Coordinates multiple local (and optional mock) libraries with persistent
/// LibraryMetadataCache sync and graceful offline handling for unmounted drives.
class LibraryManager {
public:
    explicit LibraryManager(std::filesystem::path cache_root = default_library_cache_root());

    /// Registers an existing (or optionally newly created) LocalLibrary.
    /// If the directory is currently unmounted/offline and `library_id_hint` is non-empty,
    /// registers it in offline mode so cached metadata remains browsable.
    ManagedLibrary& addOrOpenLocalLibrary(
        const std::filesystem::path& path,
        std::string_view display_name = {},
        bool create_if_missing = false,
        std::string_view library_id_hint = {},
        bool enabled = true,
        bool import_enabled = false);

    /// Registers a mock (in-memory sample) library. Generates a unique UUIDv4
    /// if `library_id_hint` is empty.
    ManagedLibrary& addMockLibrary(
        std::string_view display_name = {},
        std::string_view library_id_hint = {},
        bool enabled = true,
        bool import_enabled = false);

    /// Registers a pre-constructed ILibrary instance (e.g. MockLibrary).
    ManagedLibrary& registerLibraryInstance(
        std::shared_ptr<ILibrary> library,
        bool is_mock = false);

    /// Removes all registered libraries.
    void clear();

    /// Removes a library by ID. Returns true if removed.
    bool removeLibrary(std::string_view library_id);

    /// Updates a library's enabled flag. Returns true if found.
    bool setLibraryEnabled(std::string_view library_id, bool enabled);

    /// Updates a library's import flag. Returns true if found.
    bool setLibraryImportEnabled(std::string_view library_id, bool import_enabled);

    /// Updates a library's display name. Returns true if found.
    bool renameLibrary(std::string_view library_id, std::string_view display_name);

    /// Returns all libraries eligible as disc import targets (enabled, import flag set,
    /// online, non-mock, and writable).
    [[nodiscard]] std::vector<ManagedLibrary*> importTargetLibraries();
    [[nodiscard]] std::vector<const ManagedLibrary*> importTargetLibraries() const;

    /// Re-checks mount availability for all registered local libraries.
    void refreshOnlineStatus();

    /// Synchronizes a single library through its LibraryMetadataCache.
    /// Falls back cleanly to cached snapshot when the drive is unmounted/offline.
    LibrarySyncResult syncLibrary(std::string_view library_id) const;

    /// Builds an aggregated snapshot across all enabled libraries (suitable for
    /// "All Libraries" browsing in LibraryScreen).
    LibraryCacheSnapshot buildAggregatedSnapshot() const;

    [[nodiscard]] const std::vector<ManagedLibrary>& libraries() const noexcept { return libraries_; }
    [[nodiscard]] ManagedLibrary* findById(std::string_view library_id) noexcept;
    [[nodiscard]] const ManagedLibrary* findById(std::string_view library_id) const noexcept;
    [[nodiscard]] std::vector<ManagedLibraryConfig> exportConfigs() const;

private:
    std::filesystem::path cache_root_;
    std::vector<ManagedLibrary> libraries_{};
};

} // namespace mycds::library
