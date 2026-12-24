#include "library/library_manager.hpp"

#include "library/library_error.hpp"
#include "library/local_library.hpp"
#include "library/mock_library.hpp"

#include <algorithm>
#include <array>
#include <random>
#include <utility>

namespace mycds::library {

namespace {

std::string generate_uuid_v4() {
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::array<std::uint8_t, 16> b{};
    for (std::size_t i = 0; i < 16U; i += 8U) {
        const std::uint64_t v = gen();
        for (std::size_t j = 0; j < 8U; ++j) {
            b[i + j] = static_cast<std::uint8_t>((v >> (j * 8U)) & 0xFFU);
        }
    }
    b[6] = static_cast<std::uint8_t>((b[6] & 0x0FU) | 0x40U);
    b[8] = static_cast<std::uint8_t>((b[8] & 0x3FU) | 0x80U);

    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(36U);
    for (std::size_t i = 0; i < 16U; ++i) {
        if (i == 4U || i == 6U || i == 8U || i == 10U) {
            out.push_back('-');
        }
        out.push_back(kHex[(b[i] >> 4) & 0x0FU]);
        out.push_back(kHex[b[i] & 0x0FU]);
    }
    return out;
}

} // namespace

LibraryManager::LibraryManager(std::filesystem::path cache_root)
    : cache_root_(std::move(cache_root)) {}

ManagedLibrary& LibraryManager::addOrOpenLocalLibrary(
    const std::filesystem::path& path,
    std::string_view display_name,
    bool create_if_missing,
    std::string_view library_id_hint,
    bool enabled,
    bool import_enabled) {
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
        .type = LibraryType::LocalFilesystem,
        .path = path.string(),
        .displayName = !display_name.empty() ? std::string(display_name) : info.displayName,
        .enabled = enabled,
        .importEnabled = import_enabled,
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

ManagedLibrary& LibraryManager::addMockLibrary(
    std::string_view display_name,
    std::string_view library_id_hint,
    bool enabled,
    bool import_enabled) {
    const std::string id = library_id_hint.empty()
        ? generate_uuid_v4()
        : std::string(library_id_hint);
    const std::string name = display_name.empty()
        ? std::string("Sample Mock Library")
        : std::string(display_name);
    auto mock = create_default_mock_library(id, name);
    ManagedLibrary& entry = registerLibraryInstance(std::move(mock), true);
    entry.config.type = LibraryType::Mock;
    entry.config.displayName = name;
    entry.config.enabled = enabled;
    entry.config.importEnabled = import_enabled;
    return entry;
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
        .type = is_mock ? LibraryType::Mock : info.type,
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

void LibraryManager::clear() {
    libraries_.clear();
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

bool LibraryManager::setLibraryImportEnabled(std::string_view library_id, bool import_enabled) {
    ManagedLibrary* m = findById(library_id);
    if (!m) {
        return false;
    }
    m->config.importEnabled = import_enabled;
    return true;
}

std::vector<ManagedLibrary*> LibraryManager::importTargetLibraries() {
    std::vector<ManagedLibrary*> out;
    for (auto& m : libraries_) {
        if (!m.config.enabled || !m.config.importEnabled || !m.online || m.isMock || !m.library) {
            continue;
        }
        if (m.library->getLibraryInfo().readOnly) {
            continue;
        }
        out.push_back(&m);
    }
    return out;
}

std::vector<const ManagedLibrary*> LibraryManager::importTargetLibraries() const {
    std::vector<const ManagedLibrary*> out;
    for (const auto& m : libraries_) {
        if (!m.config.enabled || !m.config.importEnabled || !m.online || m.isMock || !m.library) {
            continue;
        }
        if (m.library->getLibraryInfo().readOnly) {
            continue;
        }
        out.push_back(&m);
    }
    return out;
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
    direct.snapshot.libraryInfo.libraryId = entry->config.libraryId;
    direct.snapshot.libraryInfo.displayName = entry->config.displayName;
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
    out.reserve(libraries_.size());
    for (const auto& m : libraries_) {
        out.push_back(m.config);
    }
    return out;
}

} // namespace mycds::library
