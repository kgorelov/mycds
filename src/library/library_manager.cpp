#include "library/library_manager.hpp"

#include "library/library_error.hpp"
#include "library/local_library.hpp"

#include <algorithm>
#include <utility>

namespace mycds::library {

LibraryManager::LibraryManager(std::filesystem::path cache_root)
    : cache_root_(std::move(cache_root)) {}

ManagedLibrary& LibraryManager::addOrOpenLocalLibrary(
    const std::filesystem::path& path,
    std::string_view display_name,
    bool create_if_missing,
    std::string_view library_id_hint,
    bool enabled) {
    std::error_code ec;
    const bool path_exists = std::filesystem::exists(path, ec) && std::filesystem::is_directory(path, ec);

    std::shared_ptr<ILibrary> opened_lib;
    LibraryInfo info{};
    bool is_online = false;

    if (path_exists) {
        if (create_if_missing) {
            opened_lib = LocalLibrary::openOrCreate(path, display_name);
        } else {
            opened_lib = LocalLibrary::open(path);
        }
        info = opened_lib->getLibraryInfo();
        is_online = info.online;
    } else if (!create_if_missing && !library_id_hint.empty()) {
        // Keep unmounted removable drives registered offline so cached metadata stays browsable.
        info.libraryId = std::string(library_id_hint);
        info.displayName = display_name.empty() ? path.filename().string() : std::string(display_name);
        info.type = LibraryType::LocalFilesystem;
        info.online = false;
        info.uriOrPath = path.string();
    } else if (create_if_missing) {
        opened_lib = LocalLibrary::create(path, display_name);
        info = opened_lib->getLibraryInfo();
        is_online = info.online;
    } else {
        throw LibraryError(
            LibraryErrorKind::Offline,
            "Library path is unavailable: '" + path.string() + "'");
    }

    ManagedLibraryConfig cfg{
        .libraryId = info.libraryId,
        .path = path.string(),
        .displayName = !display_name.empty() ? std::string(display_name) : info.displayName,
        .enabled = enabled,
    };

    auto cache = std::make_shared<LibraryMetadataCache>(cfg.libraryId, cache_root_);

    if (ManagedLibrary* existing = findById(cfg.libraryId)) {
        existing->config = std::move(cfg);
        existing->online = is_online;
        existing->isMock = false;
        existing->library = std::move(opened_lib);
        existing->cache = std::move(cache);
        return *existing;
    }

    libraries_.push_back(ManagedLibrary{
        .config = std::move(cfg),
        .online = is_online,
        .isMock = false,
        .library = std::move(opened_lib),
        .cache = std::move(cache),
    });
    return libraries_.back();
}

ManagedLibrary& LibraryManager::registerLibraryInstance(
    std::shared_ptr<ILibrary> library,
    bool is_mock) {
    if (!library) {
        throw LibraryError(LibraryErrorKind::InvalidArgument, "Cannot register null ILibrary");
    }
    const LibraryInfo info = library->getLibraryInfo();
    ManagedLibraryConfig cfg{
        .libraryId = info.libraryId,
        .path = info.uriOrPath,
        .displayName = info.displayName,
        .enabled = true,
    };
    std::shared_ptr<LibraryMetadataCache> cache;
    if (!is_mock) {
        cache = std::make_shared<LibraryMetadataCache>(cfg.libraryId, cache_root_);
    }

    if (ManagedLibrary* existing = findById(cfg.libraryId)) {
        existing->config = std::move(cfg);
        existing->online = info.online;
        existing->isMock = is_mock;
        existing->library = std::move(library);
        existing->cache = std::move(cache);
        return *existing;
    }

    libraries_.push_back(ManagedLibrary{
        .config = std::move(cfg),
        .online = info.online,
        .isMock = is_mock,
        .library = std::move(library),
        .cache = std::move(cache),
    });
    return libraries_.back();
}

bool LibraryManager::removeLibrary(std::string_view library_id) {
    const auto it = std::find_if(libraries_.begin(), libraries_.end(),
                                 [&](const ManagedLibrary& m) { return m.config.libraryId == library_id; });
    if (it == libraries_.end()) {
        return false;
    }
    libraries_.erase(it);
    return true;
}

bool LibraryManager::setLibraryEnabled(std::string_view library_id, bool enabled) {
    ManagedLibrary* m = findById(library_id);
    if (!m) {
        return false;
    }
    m->config.enabled = enabled;
    return true;
}

bool LibraryManager::renameLibrary(std::string_view library_id, std::string_view display_name) {
    ManagedLibrary* m = findById(library_id);
    if (!m) {
        return false;
    }
    if (!display_name.empty()) {
        m->config.displayName = std::string(display_name);
    }
    return true;
}

void LibraryManager::refreshOnlineStatus() {
    for (auto& entry : libraries_) {
        if (entry.isMock) {
            entry.online = entry.library ? entry.library->getLibraryInfo().online : false;
            continue;
        }
        std::error_code ec;
        const bool mounted = !entry.config.path.empty() &&
            std::filesystem::exists(std::filesystem::path(entry.config.path) / ".mycds" / "library.json", ec);
        if (mounted && !entry.library) {
            try {
                entry.library = LocalLibrary::open(entry.config.path);
            } catch (...) {
                entry.online = false;
                continue;
            }
        }
        if (mounted && entry.library) {
            entry.online = entry.library->getLibraryInfo().online;
        } else {
            entry.online = false;
            entry.library.reset();
        }
    }
}

LibrarySyncResult LibraryManager::syncLibrary(std::string_view library_id) const {
    const ManagedLibrary* entry = findById(library_id);
    if (!entry) {
        throw LibraryError(LibraryErrorKind::NotFound, "Unknown library id: " + std::string(library_id));
    }

    if (!entry->library) {
        if (entry->cache) {
            if (auto cached = entry->cache->loadCachedSnapshot()) {
                LibrarySyncResult fallback{};
                fallback.snapshot = std::move(*cached);
                fallback.snapshot.libraryInfo.online = false;
                fallback.fromOfflineFallback = true;
                return fallback;
            }
        }
        throw LibraryError(
            LibraryErrorKind::Offline,
            "Library '" + entry->config.displayName + "' is offline with no local cache");
    }

    if (entry->cache) {
        return entry->cache->syncFromLibrary(*entry->library);
    }

    // In-memory / uncached (MockLibrary) direct fetch.
    LibrarySyncResult direct{};
    direct.snapshot.libraryInfo = entry->library->getLibraryInfo();
    const auto [rev, revs] = entry->library->listDiscRevisions();
    direct.snapshot.catalogRevision = rev;
    std::vector<std::string> uids;
    uids.reserve(revs.size());
    for (const auto& r : revs) uids.push_back(r.discUid);
    if (!uids.empty()) {
        direct.snapshot.discs = entry->library->readDiscMetaBatch(uids);
    }
    direct.snapshot.playlists = entry->library->listPlaylists();
    direct.fetchedDiscCount = direct.snapshot.discs.size();
    return direct;
}

LibraryCacheSnapshot LibraryManager::buildAggregatedSnapshot() const {
    LibraryCacheSnapshot agg{};
    agg.libraryInfo.libraryId = "__all__";
    agg.libraryInfo.displayName = "All Libraries";
    agg.libraryInfo.type = LibraryType::Mock;
    agg.libraryInfo.readOnly = true;
    agg.libraryInfo.online = false;

    for (const auto& entry : libraries_) {
        if (!entry.config.enabled) continue;
        try {
            const auto res = syncLibrary(entry.config.libraryId);
            agg.libraryInfo.online = agg.libraryInfo.online || res.snapshot.libraryInfo.online;
            agg.discs.insert(agg.discs.end(), res.snapshot.discs.begin(), res.snapshot.discs.end());
            agg.playlists.insert(agg.playlists.end(), res.snapshot.playlists.begin(), res.snapshot.playlists.end());
        } catch (...) {
            // Skip offline libraries lacking a local cache.
        }
    }
    return agg;
}

ManagedLibrary* LibraryManager::findById(std::string_view library_id) noexcept {
    for (auto& m : libraries_) {
        if (m.config.libraryId == library_id) {
            return &m;
        }
    }
    return nullptr;
}

const ManagedLibrary* LibraryManager::findById(std::string_view library_id) const noexcept {
    for (const auto& m : libraries_) {
        if (m.config.libraryId == library_id) {
            return &m;
        }
    }
    return nullptr;
}

std::vector<ManagedLibraryConfig> LibraryManager::exportConfigs() const {
    std::vector<ManagedLibraryConfig> out;
    for (const auto& m : libraries_) {
        if (!m.isMock) {
            out.push_back(m.config);
        }
    }
    return out;
}

} // namespace mycds::library
