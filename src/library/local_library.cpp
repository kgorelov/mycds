#include "library/local_library.hpp"

#include "library/disc_identity.hpp"
#include "library/image_codec.hpp"
#include "library/library_error.hpp"
#include "library/library_json.hpp"
#include "metadata/metadata_store.hpp"
#include "source/image_source.hpp"
#include "source/local_file_stream.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fstream>
#include <random>
#include <set>
#include <sstream>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace mycds::library {

namespace {

namespace fs = std::filesystem;

constexpr std::size_t kMaxComponentBytes = 180U;
constexpr std::size_t kCopyChunkBytes = 1024U * 1024U;

std::string generate_uuid_v4() {
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::array<std::uint8_t, 16> b{};
    for (std::size_t i = 0; i < 16U; i += 8U) {
        std::uint64_t v = gen();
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

std::string read_text_file_or_throw(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Failed to open file: '" + path.string() + "'");
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    if (!in.good() && !in.eof()) {
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed reading file: '" + path.string() + "'");
    }
    return ss.str();
}

std::vector<std::byte> read_binary_file_or_throw(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Failed to open binary file: '" + path.string() + "'");
    }
    const auto sz = in.tellg();
    if (sz < 0) {
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to determine size of file: '" + path.string() + "'");
    }
    in.seekg(0, std::ios::beg);
    std::vector<std::byte> bytes(static_cast<std::size_t>(sz));
    if (sz > 0) {
        in.read(reinterpret_cast<char*>(bytes.data()), sz);
        if (!in.good()) {
            throw LibraryError(
                LibraryErrorKind::IoError,
                "Failed reading binary file: '" + path.string() + "'");
        }
    }
    return bytes;
}

void validate_logical_filename(std::string_view logical_name) {
    if (logical_name.empty() || logical_name == "." || logical_name == ".." ||
        logical_name.find('/') != std::string_view::npos ||
        logical_name.find('\\') != std::string_view::npos ||
        logical_name.find('\0') != std::string_view::npos) {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "Invalid logical filename: '" + std::string(logical_name) + "'");
    }
}

void copy_file_fsync(const fs::path& src, const fs::path& dst) {
    std::error_code ec;
    if (dst.has_parent_path()) {
        fs::create_directories(dst.parent_path(), ec);
    }
    const int in_fd = ::open(src.c_str(), O_RDONLY);
    if (in_fd < 0) {
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to open source file '" + src.string() + "': " + std::strerror(errno));
    }
    const fs::path tmp_dst = dst.string() + ".tmp." + std::to_string(static_cast<long>(::getpid()));
    const int out_fd = ::open(tmp_dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd < 0) {
        const int err = errno;
        (void)::close(in_fd);
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to create temp destination file '" + tmp_dst.string() + "': " + std::strerror(err));
    }

    std::vector<char> buf(kCopyChunkBytes);
    while (true) {
        const ssize_t r = ::read(in_fd, buf.data(), buf.size());
        if (r < 0) {
            if (errno == EINTR) continue;
            const int err = errno;
            (void)::close(in_fd);
            (void)::close(out_fd);
            fs::remove(tmp_dst, ec);
            throw LibraryError(LibraryErrorKind::IoError, std::string("read failed: ") + std::strerror(err));
        }
        if (r == 0) break;
        std::size_t written = 0;
        while (written < static_cast<std::size_t>(r)) {
            const ssize_t w = ::write(out_fd, buf.data() + written, static_cast<std::size_t>(r) - written);
            if (w < 0) {
                if (errno == EINTR) continue;
                const int err = errno;
                (void)::close(in_fd);
                (void)::close(out_fd);
                fs::remove(tmp_dst, ec);
                throw LibraryError(LibraryErrorKind::IoError, std::string("write failed: ") + std::strerror(err));
            }
            written += static_cast<std::size_t>(w);
        }
    }

    (void)::close(in_fd);
    if (::fsync(out_fd) != 0) {
        const int err = errno;
        (void)::close(out_fd);
        fs::remove(tmp_dst, ec);
        throw LibraryError(LibraryErrorKind::IoError, std::string("fsync failed: ") + std::strerror(err));
    }
    (void)::close(out_fd);

    fs::rename(tmp_dst, dst, ec);
    if (ec) {
        fs::remove(tmp_dst, ec);
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to rename '" + tmp_dst.string() + "' -> '" + dst.string() + "': " + ec.message());
    }
}

void write_stream_to_file_fsync(ILibraryRandomAccessStream& src, const fs::path& dst) {
    std::error_code ec;
    if (dst.has_parent_path()) {
        fs::create_directories(dst.parent_path(), ec);
    }
    const fs::path tmp_dst = dst.string() + ".tmp." + std::to_string(static_cast<long>(::getpid()));
    const int fd = ::open(tmp_dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to open staging file '" + tmp_dst.string() + "': " + std::strerror(errno));
    }

    const std::uint64_t total_size = src.size();
    std::vector<std::byte> buf(kCopyChunkBytes);
    std::uint64_t offset = 0;
    while (offset < total_size) {
        const std::size_t to_read = static_cast<std::size_t>(
            std::min<std::uint64_t>(buf.size(), total_size - offset));
        const std::size_t n = src.readAt(offset, std::span<std::byte>(buf.data(), to_read));
        if (n == 0) {
            (void)::close(fd);
            fs::remove(tmp_dst, ec);
            throw LibraryError(
                LibraryErrorKind::CorruptData,
                "Unexpected EOF while staging '" + src.logicalName() + "'");
        }
        std::size_t written = 0;
        const auto* ptr = reinterpret_cast<const char*>(buf.data());
        while (written < n) {
            const ssize_t w = ::write(fd, ptr + written, n - written);
            if (w < 0) {
                if (errno == EINTR) continue;
                const int err = errno;
                (void)::close(fd);
                fs::remove(tmp_dst, ec);
                throw LibraryError(
                    LibraryErrorKind::IoError,
                    "Failed writing staging file '" + tmp_dst.string() + "': " + std::strerror(err));
            }
            written += static_cast<std::size_t>(w);
        }
        offset += static_cast<std::uint64_t>(n);
    }

    if (::fsync(fd) != 0) {
        const int err = errno;
        (void)::close(fd);
        fs::remove(tmp_dst, ec);
        throw LibraryError(LibraryErrorKind::IoError, std::string("fsync failed: ") + std::strerror(err));
    }
    (void)::close(fd);

    fs::rename(tmp_dst, dst, ec);
    if (ec) {
        fs::remove(tmp_dst, ec);
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to finalize staging file '" + dst.string() + "': " + ec.message());
    }
}

void remove_empty_parent_if_inside(const fs::path& dir, const fs::path& stop_root) noexcept {
    std::error_code ec;
    fs::path cur = dir;
    while (cur != stop_root && cur.has_parent_path() && cur != cur.parent_path()) {
        if (fs::exists(cur, ec) && fs::is_empty(cur, ec)) {
            fs::remove(cur, ec);
            cur = cur.parent_path();
        } else {
            break;
        }
    }
}

class FlockGuard {
public:
    explicit FlockGuard(const fs::path& lock_file) {
        std::error_code ec;
        if (lock_file.has_parent_path()) {
            fs::create_directories(lock_file.parent_path(), ec);
        }
        fd_ = ::open(lock_file.c_str(), O_CREAT | O_RDWR, 0644);
        if (fd_ < 0) {
            throw LibraryError(
                LibraryErrorKind::IoError,
                "Failed to open library lockfile '" + lock_file.string() + "': " + std::strerror(errno));
        }
        while (::flock(fd_, LOCK_EX) != 0) {
            if (errno == EINTR) continue;
            const int err = errno;
            (void)::close(fd_);
            fd_ = -1;
            throw LibraryError(
                LibraryErrorKind::IoError,
                "Failed to acquire library lock: " + std::string(std::strerror(err)));
        }
    }

    ~FlockGuard() {
        if (fd_ >= 0) {
            (void)::flock(fd_, LOCK_UN);
            (void)::close(fd_);
            fd_ = -1;
        }
    }

    FlockGuard(const FlockGuard&) = delete;
    FlockGuard& operator=(const FlockGuard&) = delete;

private:
    int fd_{-1};
};

} // namespace

LocalLibraryPathInspection inspect_local_library_path(const fs::path& path) {
    LocalLibraryPathInspection out{};
    if (path.empty()) {
        out.status = LocalLibraryPathStatus::DoesNotExist;
        out.detail = "Please specify a directory path.";
        return out;
    }

    std::error_code ec;
    if (!fs::exists(path, ec)) {
        out.status = LocalLibraryPathStatus::DoesNotExist;
        out.detail = "Path does not exist.";
        return out;
    }
    if (!fs::is_directory(path, ec)) {
        out.status = LocalLibraryPathStatus::NotADirectory;
        out.detail = "Path is not a directory.";
        return out;
    }

    const fs::path manifest_path = path / ".mycds" / "library.json";
    if (fs::exists(manifest_path, ec) && fs::is_regular_file(manifest_path, ec)) {
        try {
            const std::string text = read_text_file_or_throw(manifest_path);
            const auto json = parse_json(text);
            if (json.has_value()) {
                const LibraryInfo info = library_info_from_json(*json);
                out.status = LocalLibraryPathStatus::ExistingLibrary;
                out.existingLibraryId = info.libraryId;
                out.existingDisplayName = info.displayName;
                out.detail = "Existing MyCDs library: " + info.displayName;
                return out;
            }
        } catch (...) {
            // Fall through to non-empty non-library classification if manifest is corrupt.
        }
        out.status = LocalLibraryPathStatus::NonEmptyOtherDirectory;
        out.detail = "Directory contains a corrupt or invalid .mycds/library.json.";
        return out;
    }

    const bool empty = fs::is_empty(path, ec);
    if (ec) {
        out.status = LocalLibraryPathStatus::NonEmptyOtherDirectory;
        out.detail = "Cannot inspect directory: " + ec.message();
        return out;
    }
    if (empty) {
        out.status = LocalLibraryPathStatus::EmptyDirectory;
        out.detail = "Directory is empty (ready to create a new MyCDs library).";
        return out;
    }

    out.status = LocalLibraryPathStatus::NonEmptyOtherDirectory;
    out.detail = "Directory is not empty and is not a MyCDs library.";
    return out;
}

std::string sanitize_path_component(std::string_view input, std::string_view fallback) {
    std::string out;
    out.reserve(std::min(input.size(), kMaxComponentBytes));

    for (std::size_t i = 0; i < input.size();) {
        const auto b0 = static_cast<unsigned char>(input[i]);
        if (b0 < 0x80U) {
            char c = static_cast<char>(b0);
            if (b0 < 0x20U ||
                c == '/' || c == '\\' || c == ':' || c == '*' ||
                c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
                c = '_';
            }
            if (out.size() + 1U > kMaxComponentBytes) {
                break;
            }
            out.push_back(c);
            ++i;
            continue;
        }

        // Preserve complete UTF-8 multi-byte sequences without splitting mid-codepoint.
        std::size_t seq_len = 1U;
        if ((b0 & 0xE0U) == 0xC0U) seq_len = 2U;
        else if ((b0 & 0xF0U) == 0xE0U) seq_len = 3U;
        else if ((b0 & 0xF8U) == 0xF0U) seq_len = 4U;

        if (i + seq_len > input.size() || out.size() + seq_len > kMaxComponentBytes) {
            break;
        }
        out.append(input.substr(i, seq_len));
        i += seq_len;
    }

    // Trim leading/trailing spaces and trailing dots (exFAT/NTFS compatibility).
    while (!out.empty() && (out.front() == ' ' || out.front() == '\t')) {
        out.erase(out.begin());
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '\t' || out.back() == '.')) {
        out.pop_back();
    }

    if (out.empty() || out == "." || out == "..") {
        return std::string(fallback);
    }
    return out;
}

LocalLibrary::LocalLibrary(fs::path root_path, LibraryInfo info, bool read_only)
    : root_path_(std::move(root_path)),
      info_(std::move(info)) {
    info_.type = LibraryType::LocalFilesystem;
    info_.readOnly = read_only;
    info_.online = true;
    info_.uriOrPath = root_path_.string();
}

std::unique_ptr<LocalLibrary> LocalLibrary::create(
    const fs::path& root_path,
    std::string_view display_name) {
    std::error_code ec;
    const fs::path abs_root = fs::weakly_canonical(root_path, ec);
    const fs::path root = ec ? fs::absolute(root_path) : abs_root;
    const fs::path manifest_path = root / ".mycds" / "library.json";

    if (fs::exists(manifest_path, ec)) {
        throw LibraryError(
            LibraryErrorKind::AlreadyExists,
            "A MyCDs library already exists at '" + root.string() + "'");
    }

    fs::create_directories(root / ".mycds" / "staging", ec);
    if (ec) {
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to create library control directory at '" + root.string() + "': " + ec.message());
    }
    fs::create_directories(root / "Playlists", ec);
    if (ec) {
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to create Playlists directory at '" + root.string() + "': " + ec.message());
    }

    LibraryInfo info{};
    info.libraryId = generate_uuid_v4();
    info.displayName = display_name.empty() ? "Local CD Library" : std::string(display_name);
    info.type = LibraryType::LocalFilesystem;
    info.readOnly = false;
    info.online = true;
    info.catalogRevision = 0;
    info.uriOrPath = root.string();

    JsonValue manifest = to_json(info);
    manifest.object_val["schemaVersion"] = JsonValue::make_uint(1);
    manifest.object_val["createdAtIso"] = JsonValue::make_string(current_utc_iso8601());
    atomic_write_file(manifest_path, serialize_json(manifest));

    std::unique_ptr<LocalLibrary> lib(new LocalLibrary(root, std::move(info), false));
    lib->saveCatalogToDisk(Catalog{});
    return lib;
}

std::unique_ptr<LocalLibrary> LocalLibrary::open(
    const fs::path& root_path,
    bool read_only,
    std::chrono::seconds orphan_ttl) {
    std::error_code ec;
    if (!fs::exists(root_path, ec) || !fs::is_directory(root_path, ec)) {
        throw LibraryError(
            LibraryErrorKind::Offline,
            "Library path is unavailable: '" + root_path.string() + "'");
    }
    const fs::path abs_root = fs::weakly_canonical(root_path, ec);
    const fs::path root = ec ? fs::absolute(root_path) : abs_root;
    const fs::path manifest_path = root / ".mycds" / "library.json";

    if (!fs::exists(manifest_path, ec)) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Missing .mycds/library.json in '" + root.string() + "'");
    }

    const std::string text = read_text_file_or_throw(manifest_path);
    std::string parse_err;
    const auto json = parse_json(text, &parse_err);
    if (!json.has_value()) {
        throw LibraryError(
            LibraryErrorKind::CorruptData,
            "Corrupt .mycds/library.json: " + parse_err);
    }

    LibraryInfo info = library_info_from_json(*json);
    std::unique_ptr<LocalLibrary> lib(new LocalLibrary(root, std::move(info), read_only));
    const Catalog cat = lib->loadCatalogFromDisk();
    lib->info_.catalogRevision = cat.catalogRevision;

    if (!read_only && orphan_ttl.count() >= 0) {
        (void)lib->cleanupOrphanStaging(orphan_ttl);
    }
    return lib;
}

std::unique_ptr<LocalLibrary> LocalLibrary::openOrCreate(
    const fs::path& root_path,
    std::string_view display_name) {
    std::error_code ec;
    if (fs::exists(root_path / ".mycds" / "library.json", ec)) {
        return open(root_path);
    }
    return create(root_path, display_name);
}

fs::path LocalLibrary::controlDir() const { return root_path_ / ".mycds"; }
fs::path LocalLibrary::libraryManifestPath() const { return controlDir() / "library.json"; }
fs::path LocalLibrary::catalogPath() const { return controlDir() / "catalog.json"; }
fs::path LocalLibrary::lockPath() const { return controlDir() / "lock"; }
fs::path LocalLibrary::stagingRootDir() const { return controlDir() / "staging"; }
fs::path LocalLibrary::playlistsDir() const { return root_path_ / "Playlists"; }

void LocalLibrary::ensureRootExists() const {
    std::error_code ec;
    if (!fs::exists(root_path_, ec) || !fs::is_directory(root_path_, ec)) {
        throw LibraryError(
            LibraryErrorKind::Offline,
            "Library path is offline: '" + root_path_.string() + "'");
    }
}

void LocalLibrary::ensureWritable() const {
    ensureRootExists();
    if (info_.readOnly) {
        throw LibraryError(
            LibraryErrorKind::ReadOnly,
            "Library '" + info_.libraryId + "' is opened read-only");
    }
}

bool read_catalog_file_stamp(
    const fs::path& path,
    std::uint64_t& dev,
    std::uint64_t& ino,
    std::uint64_t& size,
    std::int64_t& mtime_sec,
    std::int64_t& mtime_nsec) noexcept {
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0) {
        return false;
    }
    dev = static_cast<std::uint64_t>(st.st_dev);
    ino = static_cast<std::uint64_t>(st.st_ino);
    size = static_cast<std::uint64_t>(st.st_size);
    mtime_sec = static_cast<std::int64_t>(st.st_mtim.tv_sec);
    mtime_nsec = static_cast<std::int64_t>(st.st_mtim.tv_nsec);
    return true;
}

LocalLibrary::Catalog LocalLibrary::loadCatalogFromDisk(bool bypass_cache) const {
    ensureRootExists();
    const fs::path cat_path = catalogPath();

    const auto read_stamp = [&cat_path]() {
        CatalogFileStamp stamp{};
        stamp.valid = read_catalog_file_stamp(
            cat_path, stamp.dev, stamp.ino, stamp.size, stamp.mtimeSec, stamp.mtimeNsec);
        return stamp;
    };

    const auto now = std::chrono::steady_clock::now();
    if (!bypass_cache) {
        std::lock_guard<std::mutex> cache_lock(cache_mutex_);
        if (cache_valid_) {
            if ((now - cached_at_) < cache_ttl_) {
                return cached_catalog_;
            }
            const CatalogFileStamp cur_stamp = read_stamp();
            if (cur_stamp.valid && cur_stamp == cached_stamp_) {
                cached_at_ = now;
                return cached_catalog_;
            }
        }
    }

    const CatalogFileStamp pre_stamp = read_stamp();
    if (!pre_stamp.valid) {
        std::lock_guard<std::mutex> cache_lock(cache_mutex_);
        cache_valid_ = false;
        cached_catalog_ = Catalog{};
        cached_stamp_ = CatalogFileStamp{};
        return Catalog{};
    }

    const std::string text = read_text_file_or_throw(cat_path);
    std::string parse_err;
    const auto root = parse_json(text, &parse_err);
    if (!root.has_value() || root->type != JsonValue::Type::Object) {
        throw LibraryError(
            LibraryErrorKind::CorruptData,
            "Corrupt .mycds/catalog.json: " + parse_err);
    }

    Catalog cat{};
    cat.catalogRevision = root->get_uint("catalogRevision").value_or(0);

    if (const JsonValue* discs_obj = root->get_object("discs")) {
        for (const auto& [uid, val] : discs_obj->object_val) {
            if (val.type != JsonValue::Type::Object) continue;
            const auto rel_dir = val.get_string("relDir");
            const JsonValue* sum_obj = val.get_object("summary");
            if (!rel_dir.has_value() || !sum_obj) continue;
            cat.discs[uid] = CatalogDiscEntry{
                .relDir = std::string(*rel_dir),
                .summary = disc_summary_from_json(*sum_obj),
            };
        }
    }

    if (const JsonValue* pls_obj = root->get_object("playlists")) {
        for (const auto& [id, val] : pls_obj->object_val) {
            if (val.type != JsonValue::Type::Object) continue;
            const auto rel_path = val.get_string("relPath");
            const JsonValue* sum_obj = val.get_object("summary");
            if (!rel_path.has_value() || !sum_obj) continue;
            cat.playlists[id] = CatalogPlaylistEntry{
                .relPath = std::string(*rel_path),
                .summary = playlist_summary_from_json(*sum_obj),
            };
        }
    }

    {
        std::lock_guard<std::mutex> cache_lock(cache_mutex_);
        cached_catalog_ = cat;
        cached_stamp_ = pre_stamp;
        cached_at_ = std::chrono::steady_clock::now();
        cache_valid_ = true;
        ++catalog_disk_reads_;
    }
    return cat;
}

void LocalLibrary::saveCatalogToDisk(const Catalog& catalog) const {
    JsonValue root = JsonValue::make_object();
    root.object_val["schemaVersion"] = JsonValue::make_uint(1);
    root.object_val["libraryId"] = JsonValue::make_string(info_.libraryId);
    root.object_val["catalogRevision"] = JsonValue::make_uint(catalog.catalogRevision);
    root.object_val["updatedAtIso"] = JsonValue::make_string(current_utc_iso8601());

    JsonValue discs_obj = JsonValue::make_object();
    for (const auto& [uid, entry] : catalog.discs) {
        JsonValue e = JsonValue::make_object();
        e.object_val["relDir"] = JsonValue::make_string(entry.relDir);
        e.object_val["summary"] = to_json(entry.summary);
        discs_obj.object_val[uid] = std::move(e);
    }
    root.object_val["discs"] = std::move(discs_obj);

    JsonValue pls_obj = JsonValue::make_object();
    for (const auto& [id, entry] : catalog.playlists) {
        JsonValue e = JsonValue::make_object();
        e.object_val["relPath"] = JsonValue::make_string(entry.relPath);
        e.object_val["summary"] = to_json(entry.summary);
        pls_obj.object_val[id] = std::move(e);
    }
    root.object_val["playlists"] = std::move(pls_obj);

    atomic_write_file(catalogPath(), serialize_json(root));

    CatalogFileStamp stamp{};
    stamp.valid = read_catalog_file_stamp(
        catalogPath(), stamp.dev, stamp.ino, stamp.size, stamp.mtimeSec, stamp.mtimeNsec);
    std::lock_guard<std::mutex> cache_lock(cache_mutex_);
    cached_catalog_ = catalog;
    cached_stamp_ = stamp;
    cached_at_ = std::chrono::steady_clock::now();
    cache_valid_ = stamp.valid;
}

void LocalLibrary::setCatalogCacheTtl(std::chrono::milliseconds ttl) noexcept {
    std::lock_guard<std::mutex> cache_lock(cache_mutex_);
    cache_ttl_ = (ttl < std::chrono::milliseconds::zero())
        ? std::chrono::milliseconds::zero()
        : ttl;
}

void LocalLibrary::invalidateCatalogCache() noexcept {
    std::lock_guard<std::mutex> cache_lock(cache_mutex_);
    cache_valid_ = false;
    cached_stamp_ = CatalogFileStamp{};
}

std::uint64_t LocalLibrary::catalogDiskReadCount() const noexcept {
    std::lock_guard<std::mutex> cache_lock(cache_mutex_);
    return catalog_disk_reads_;
}

void LocalLibrary::checkDiscUniqueness(
    const Catalog& catalog,
    const std::string& candidateUid,
    const std::string& tocSignature,
    const std::string& edition,
    bool allowDuplicateToc) const {
    if (const auto it = catalog.discs.find(candidateUid); it != catalog.discs.end()) {
        throw LibraryError(
            LibraryErrorKind::AlreadyExists,
            "Disc already exists with DiscUid " + candidateUid,
            candidateUid);
    }

    const std::string norm_edition = normalize_edition(edition);
    if (allowDuplicateToc && norm_edition.empty()) {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "allowDuplicateToc requires a non-empty edition label");
    }

    for (const auto& [uid, entry] : catalog.discs) {
        if (entry.summary.tocSignature != tocSignature) {
            continue;
        }
        if (!allowDuplicateToc) {
            throw LibraryError(
                LibraryErrorKind::AlreadyExists,
                "Disc with matching TOC already exists: " + uid,
                uid);
        }
        if (normalize_edition(entry.summary.edition) == norm_edition) {
            throw LibraryError(
                LibraryErrorKind::AlreadyExists,
                "Disc edition '" + edition + "' with matching TOC already exists: " + uid,
                uid);
        }
    }
}

RescanReport LocalLibrary::rescan() {
    ensureWritable();
    std::lock_guard<std::mutex> lock(mutex_);
    FlockGuard flock(lockPath());

    const Catalog prev = loadCatalogFromDisk(true);
    Catalog rebuilt{};
    rebuilt.catalogRevision = prev.catalogRevision + 1;
    std::size_t skipped = 0;

    std::error_code ec;
    const fs::path ctrl = controlDir();
    const fs::path pls_dir = playlistsDir();

    for (fs::recursive_directory_iterator it(
             root_path_,
             fs::directory_options::skip_permission_denied,
             ec);
         !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        const fs::path& p = it->path();
        if (p == ctrl || p == pls_dir) {
            it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec) || p.filename() != "disc.json") {
            continue;
        }
        try {
            const std::string text = read_text_file_or_throw(p);
            const auto json = parse_json(text);
            if (!json.has_value()) {
                ++skipped;
                continue;
            }
            DiscRecord rec = disc_record_from_json(*json);
            const fs::path rel = fs::relative(p.parent_path(), root_path_, ec);
            if (ec) {
                ++skipped;
                continue;
            }
            rebuilt.discs[rec.discUid] = CatalogDiscEntry{
                .relDir = rel.generic_string(),
                .summary = make_disc_summary(rec),
            };
        } catch (...) {
            ++skipped;
        }
    }

    if (fs::exists(pls_dir, ec) && fs::is_directory(pls_dir, ec)) {
        for (const auto& entry : fs::directory_iterator(pls_dir, ec)) {
            if (!entry.is_regular_file(ec) || entry.path().extension() != ".json") {
                continue;
            }
            try {
                const std::string text = read_text_file_or_throw(entry.path());
                const auto json = parse_json(text);
                if (!json.has_value()) {
                    ++skipped;
                    continue;
                }
                Playlist pl = playlist_from_json(*json);
                const fs::path rel = fs::relative(entry.path(), root_path_, ec);
                rebuilt.playlists[pl.summary.playlistId] = CatalogPlaylistEntry{
                    .relPath = rel.generic_string(),
                    .summary = pl.summary,
                };
            } catch (...) {
                ++skipped;
            }
        }
    }

    saveCatalogToDisk(rebuilt);
    info_.catalogRevision = rebuilt.catalogRevision;

    return RescanReport{
        .newCatalogRevision = rebuilt.catalogRevision,
        .discCount = rebuilt.discs.size(),
        .playlistCount = rebuilt.playlists.size(),
        .skippedCorruptCount = skipped,
    };
}

std::size_t LocalLibrary::cleanupOrphanStaging(std::chrono::seconds ttl) {
    std::error_code ec;
    const fs::path staging = stagingRootDir();
    if (!fs::exists(staging, ec) || !fs::is_directory(staging, ec)) {
        return 0;
    }
    const auto now = fs::file_time_type::clock::now();
    std::size_t removed = 0;
    for (const auto& entry : fs::directory_iterator(staging, ec)) {
        if (!entry.is_directory(ec)) continue;
        const std::string name = entry.path().filename().string();
        if (transactions_.find(name) != transactions_.end()) {
            continue;
        }
        const auto mtime = entry.last_write_time(ec);
        if (ec) continue;
        const auto age = std::chrono::duration_cast<std::chrono::seconds>(now - mtime);
        if (age >= ttl) {
            fs::remove_all(entry.path(), ec);
            if (!ec) ++removed;
        }
    }
    return removed;
}

LibraryInfo LocalLibrary::getLibraryInfo() const {
    std::lock_guard<std::mutex> lock(mutex_);
    LibraryInfo copy = info_;
    std::error_code ec;
    copy.online = fs::exists(root_path_, ec) && fs::is_directory(root_path_, ec);
    if (copy.online && fs::exists(catalogPath(), ec)) {
        try {
            copy.catalogRevision = loadCatalogFromDisk().catalogRevision;
        } catch (...) {
            // Keep cached revision if catalog is momentarily unreadable.
        }
    }
    return copy;
}

std::pair<std::uint64_t, std::vector<DiscRevisionEntry>> LocalLibrary::listDiscRevisions() const {
    std::lock_guard<std::mutex> lock(mutex_);
    const Catalog cat = loadCatalogFromDisk();
    std::vector<DiscRevisionEntry> revs;
    revs.reserve(cat.discs.size());
    for (const auto& [uid, entry] : cat.discs) {
        revs.push_back(DiscRevisionEntry{
            .discUid = uid,
            .metaRevision = entry.summary.metaRevision,
            .artworkRevision = entry.summary.artworkRevision,
        });
    }
    return {cat.catalogRevision, revs};
}

std::vector<DiscSummary> LocalLibrary::listDiscs() const {
    std::lock_guard<std::mutex> lock(mutex_);
    const Catalog cat = loadCatalogFromDisk();
    std::vector<DiscSummary> out;
    out.reserve(cat.discs.size());
    for (const auto& [uid, entry] : cat.discs) {
        (void)uid;
        out.push_back(entry.summary);
    }
    return out;
}

std::vector<DiscSummary> LocalLibrary::findDiscsByToc(std::string_view tocSignature) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const Catalog cat = loadCatalogFromDisk();
    std::vector<DiscSummary> out;
    for (const auto& [uid, entry] : cat.discs) {
        (void)uid;
        if (entry.summary.tocSignature == tocSignature) {
            out.push_back(entry.summary);
        }
    }
    return out;
}

DiscRecord LocalLibrary::readDiscMeta(std::string_view discUid) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const Catalog cat = loadCatalogFromDisk();
    const auto it = cat.discs.find(std::string(discUid));
    if (it == cat.discs.end()) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Disc not found: " + std::string(discUid));
    }
    const fs::path disc_json = root_path_ / it->second.relDir / "disc.json";
    const std::string text = read_text_file_or_throw(disc_json);
    const auto json = parse_json(text);
    if (!json.has_value()) {
        throw LibraryError(
            LibraryErrorKind::CorruptData,
            "Corrupt disc.json at '" + disc_json.string() + "'");
    }
    return disc_record_from_json(*json);
}

std::vector<DiscRecord> LocalLibrary::readDiscMetaBatch(
    std::span<const std::string> discUids) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const Catalog cat = loadCatalogFromDisk();
    std::vector<DiscRecord> out;
    out.reserve(discUids.size());
    for (const auto& uid : discUids) {
        const auto it = cat.discs.find(uid);
        if (it == cat.discs.end()) {
            continue;
        }
        const fs::path disc_json = root_path_ / it->second.relDir / "disc.json";
        std::error_code ec;
        if (!fs::exists(disc_json, ec)) {
            continue;
        }
        const std::string text = read_text_file_or_throw(disc_json);
        const auto json = parse_json(text);
        if (!json.has_value()) {
            throw LibraryError(
                LibraryErrorKind::CorruptData,
                "Corrupt disc.json at '" + disc_json.string() + "'");
        }
        out.push_back(disc_record_from_json(*json));
    }
    return out;
}

std::vector<ArtworkPayload> LocalLibrary::readDiscImages(
    std::string_view discUid,
    const ArtworkQuery& query) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const Catalog cat = loadCatalogFromDisk();
    const auto it = cat.discs.find(std::string(discUid));
    if (it == cat.discs.end()) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Disc not found: " + std::string(discUid));
    }
    const fs::path disc_dir = root_path_ / it->second.relDir;
    const auto json = parse_json(read_text_file_or_throw(disc_dir / "disc.json"));
    if (!json.has_value()) {
        throw LibraryError(LibraryErrorKind::CorruptData, "Corrupt disc.json");
    }
    const DiscRecord rec = disc_record_from_json(*json);

    std::vector<ArtworkPayload> results;
    for (const auto& art : rec.artworks) {
        if (query.role.has_value() && art.role != *query.role) {
            continue;
        }
        if (query.index.has_value() && art.index != *query.index) {
            continue;
        }

        const std::string ext = mime_type_to_extension(art.mimeType);
        fs::path file_path;
        if (query.variant == ArtworkVariant::Original) {
            file_path = disc_dir / artwork_original_filename(art.role, art.index, ext);
        } else {
            file_path = disc_dir / ".thumbs" / artwork_thumbnail_filename(art.role, art.index, query.variant);
            std::error_code ec;
            if (!fs::exists(file_path, ec)) {
                file_path = disc_dir / artwork_original_filename(art.role, art.index, ext);
            }
        }

        std::error_code ec;
        if (!fs::exists(file_path, ec)) {
            continue;
        }

        ArtworkPayload payload{};
        payload.descriptor = art;
        payload.variant = query.variant;
        payload.data = read_binary_file_or_throw(file_path);
        results.push_back(std::move(payload));

        if (query.maxCount > 0 && results.size() >= query.maxCount) {
            break;
        }
    }
    return results;
}

std::shared_ptr<ILibraryRandomAccessStream> LocalLibrary::openDiscFileStream(
    std::string_view discUid,
    std::string_view logicalFilename) const {
    validate_logical_filename(logicalFilename);
    std::lock_guard<std::mutex> lock(mutex_);
    const Catalog cat = loadCatalogFromDisk();
    const auto it = cat.discs.find(std::string(discUid));
    if (it == cat.discs.end()) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Disc not found: " + std::string(discUid));
    }
    const fs::path full_path = root_path_ / it->second.relDir / std::string(logicalFilename);
    return std::make_shared<LocalFileRandomAccessStream>(full_path, std::string(logicalFilename));
}

std::unique_ptr<mycds::DiscSource> LocalLibrary::openDiscSource(
    std::string_view discUid,
    std::string_view preferredFormatId) const {
    const DiscRecord rec = readDiscMeta(discUid);
    if (rec.kind == DiscKind::MetadataOnly) {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "Disc " + std::string(discUid) + " is MetadataOnly and has no playable audio data");
    }
    if (rec.formats.empty()) {
        throw LibraryError(
            LibraryErrorKind::CorruptData,
            "Disc " + std::string(discUid) + " has no registered audio data formats");
    }

    const DiscDataFormat* chosen = nullptr;
    if (!preferredFormatId.empty()) {
        for (const auto& f : rec.formats) {
            if (f.formatId == preferredFormatId) {
                chosen = &f;
                break;
            }
        }
        if (!chosen) {
            throw LibraryError(
                LibraryErrorKind::NotFound,
                "Format '" + std::string(preferredFormatId) + "' not found on disc " + std::string(discUid));
        }
    } else {
        chosen = &rec.formats.front();
    }

    // Build an opener bound to the disc's committed directory on disk.
    fs::path disc_dir;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const Catalog cat = loadCatalogFromDisk();
        const auto it = cat.discs.find(std::string(discUid));
        if (it == cat.discs.end()) {
            throw LibraryError(LibraryErrorKind::NotFound, "Disc not found: " + std::string(discUid));
        }
        disc_dir = root_path_ / it->second.relDir;
    }

    LibraryStreamOpener opener = [disc_dir](std::string_view logical)
        -> std::shared_ptr<ILibraryRandomAccessStream> {
        validate_logical_filename(logical);
        const fs::path p = disc_dir / std::string(logical);
        std::error_code ec;
        if (!fs::exists(p, ec) || !fs::is_regular_file(p, ec)) {
            return nullptr;
        }
        return std::make_shared<LocalFileRandomAccessStream>(p, std::string(logical));
    };

    try {
        return open_image_source(chosen->descriptorFilename, std::move(opener));
    } catch (const mycds::DiscSourceError& ex) {
        throw LibraryError(LibraryErrorKind::CorruptData, ex.what());
    }
}

std::vector<PlaylistSummary> LocalLibrary::listPlaylists() const {
    std::lock_guard<std::mutex> lock(mutex_);
    const Catalog cat = loadCatalogFromDisk();
    std::vector<PlaylistSummary> out;
    out.reserve(cat.playlists.size());
    for (const auto& [id, entry] : cat.playlists) {
        (void)id;
        out.push_back(entry.summary);
    }
    return out;
}

Playlist LocalLibrary::readPlaylist(std::string_view playlistId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const Catalog cat = loadCatalogFromDisk();
    const auto it = cat.playlists.find(std::string(playlistId));
    if (it == cat.playlists.end()) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Playlist not found: " + std::string(playlistId));
    }
    const fs::path full_path = root_path_ / it->second.relPath;
    const auto json = parse_json(read_text_file_or_throw(full_path));
    if (!json.has_value()) {
        throw LibraryError(LibraryErrorKind::CorruptData, "Corrupt playlist JSON: " + full_path.string());
    }
    return playlist_from_json(*json);
}

LocalLibrary::TransactionState& LocalLibrary::requireTransactionLocked(const TransactionId& tx) {
    const auto it = transactions_.find(tx.value);
    if (it == transactions_.end()) {
        throw LibraryError(
            LibraryErrorKind::TransactionClosed,
            "Transaction is not active: " + tx.value);
    }
    return it->second;
}

LocalLibrary::StagedDiscOp& LocalLibrary::ensureStagedDiscLocked(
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

    const Catalog cat = loadCatalogFromDisk();
    const auto it = cat.discs.find(key);
    if (it == cat.discs.end()) {
        throw LibraryError(LibraryErrorKind::NotFound, "Disc not found: " + key);
    }

    const fs::path disc_json = root_path_ / it->second.relDir / "disc.json";
    const auto json = parse_json(read_text_file_or_throw(disc_json));
    if (!json.has_value()) {
        throw LibraryError(LibraryErrorKind::CorruptData, "Corrupt disc.json: " + disc_json.string());
    }

    StagedDiscOp op{};
    op.isCreate = false;
    op.record = disc_record_from_json(*json);
    op.observedMetaRevision = op.record.metaRevision;
    op.observedArtworkRevision = op.record.artworkRevision;
    op.stagingDir = st.stagingDir / "discs" / key;
    std::error_code ec;
    fs::create_directories(op.stagingDir, ec);
    auto [inserted, ok] = st.discOps.emplace(key, std::move(op));
    (void)ok;
    return inserted->second;
}

void LocalLibrary::persistTxManifest(const TransactionState& st) const {
    JsonValue tx_json = JsonValue::make_object();
    tx_json.object_val["txId"] = JsonValue::make_string(st.txId);
    tx_json.object_val["baseCatalogRevision"] = JsonValue::make_uint(st.baseCatalogRevision);
    tx_json.object_val["updatedAtIso"] = JsonValue::make_string(current_utc_iso8601());
    atomic_write_file(st.stagingDir / "tx.json", serialize_json(tx_json));
}

TransactionId LocalLibrary::beginTransaction() {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritable();
    const Catalog cat = loadCatalogFromDisk(true);
    const std::string tx_id = generate_uuid_v4();
    const fs::path tx_dir = stagingRootDir() / tx_id;
    std::error_code ec;
    fs::create_directories(tx_dir / "discs", ec);
    if (ec) {
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to create staging directory '" + tx_dir.string() + "': " + ec.message());
    }

    TransactionState st{};
    st.txId = tx_id;
    st.baseCatalogRevision = cat.catalogRevision;
    st.stagingDir = tx_dir;
    persistTxManifest(st);
    transactions_.emplace(tx_id, std::move(st));
    return TransactionId{tx_id, cat.catalogRevision};
}

std::string LocalLibrary::createDisc(
    const TransactionId& tx,
    const DiscCreateParams& params) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritable();
    TransactionState& st = requireTransactionLocked(tx);

    if (params.tracks.empty()) {
        throw LibraryError(LibraryErrorKind::InvalidArgument, "Cannot create disc with zero tracks");
    }

    const std::string toc_sig = compute_toc_signature(
        params.kind,
        params.discInfo,
        params.tracks,
        params.metadata.discMetadata,
        params.metadata.trackMetadata);
    const std::string uid = compute_disc_uid(toc_sig, params.metadata.edition);

    // Pre-flight duplicate check against committed catalog.
    const Catalog cat = loadCatalogFromDisk();
    checkDiscUniqueness(cat, uid, toc_sig, params.metadata.edition, params.allowDuplicateToc);

    // Guard against duplicate staging within the same transaction.
    for (const auto& [staged_uid, staged_op] : st.discOps) {
        if (staged_op.isDelete) continue;
        if (staged_uid == uid) {
            throw LibraryError(
                LibraryErrorKind::AlreadyExists,
                "Disc already staged in this transaction: " + uid,
                uid);
        }
        if (staged_op.record.tocSignature == toc_sig &&
            (!params.allowDuplicateToc ||
             normalize_edition(staged_op.record.edition) == normalize_edition(params.metadata.edition))) {
            throw LibraryError(
                LibraryErrorKind::AlreadyExists,
                "Disc with matching TOC already staged in this transaction: " + staged_uid,
                staged_uid);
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

    const fs::path disc_staging = st.stagingDir / "discs" / uid;
    std::error_code ec;
    fs::create_directories(disc_staging, ec);
    atomic_write_file(disc_staging / "disc.json", serialize_json(to_json(rec)));

    StagedDiscOp op{};
    op.isCreate = true;
    op.allowDuplicateToc = params.allowDuplicateToc;
    op.metaDirty = true;
    op.record = std::move(rec);
    op.stagingDir = disc_staging;
    st.discOps[uid] = std::move(op);
    persistTxManifest(st);
    return uid;
}

void LocalLibrary::writeDiscDataFile(
    const TransactionId& tx,
    std::string_view discUid,
    std::string_view logicalFilename,
    ILibraryRandomAccessStream& sourceStream) {
    validate_logical_filename(logicalFilename);
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritable();
    TransactionState& st = requireTransactionLocked(tx);
    StagedDiscOp& op = ensureStagedDiscLocked(st, discUid);

    const std::string fname(logicalFilename);
    const fs::path dst = op.stagingDir / fname;
    write_stream_to_file_fsync(sourceStream, dst);

    if (std::find(op.stagedDataFiles.begin(), op.stagedDataFiles.end(), fname) ==
        op.stagedDataFiles.end()) {
        op.stagedDataFiles.push_back(fname);
    }
    op.metaDirty = true;
    persistTxManifest(st);
}

void LocalLibrary::registerDiscDataFormat(
    const TransactionId& tx,
    std::string_view discUid,
    const DiscDataFormat& format) {
    validate_logical_filename(format.descriptorFilename);
    for (const auto& f : format.dataFiles) {
        validate_logical_filename(f);
    }

    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritable();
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
    atomic_write_file(op.stagingDir / "disc.json", serialize_json(to_json(op.record)));
}

void LocalLibrary::writeDiscMeta(
    const TransactionId& tx,
    std::string_view discUid,
    const DiscMetadataUpdate& metadata) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritable();
    TransactionState& st = requireTransactionLocked(tx);
    StagedDiscOp& op = ensureStagedDiscLocked(st, discUid);

    op.record.discMetadata = metadata.discMetadata;
    op.record.trackMetadata = metadata.trackMetadata;
    op.record.edition = metadata.edition;
    op.record.editorialArticles = metadata.editorialArticles;
    op.record.updatedAtIso = current_utc_iso8601();
    op.metaDirty = true;
    atomic_write_file(op.stagingDir / "disc.json", serialize_json(to_json(op.record)));
}

ArtworkDescriptor LocalLibrary::putDiscImage(
    const TransactionId& tx,
    std::string_view discUid,
    const ArtworkWriteRequest& request) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritable();
    TransactionState& st = requireTransactionLocked(tx);
    StagedDiscOp& op = ensureStagedDiscLocked(st, discUid);

    if (request.data.empty()) {
        throw LibraryError(LibraryErrorKind::InvalidArgument, "Artwork payload cannot be empty");
    }

    const ImageDimensions dims = probe_image_dimensions(request.data);
    const std::string mime = request.mimeType.empty() ? "image/jpeg" : request.mimeType;
    const std::string ext = mime_type_to_extension(mime);
    const std::string orig_name = artwork_original_filename(request.role, request.index, ext);
    const std::string thumb_256_name =
        artwork_thumbnail_filename(request.role, request.index, ArtworkVariant::ThumbnailSmall);
    const std::string thumb_512_name =
        artwork_thumbnail_filename(request.role, request.index, ArtworkVariant::ThumbnailMedium);

    // Stage original + auto-generated 256px and 512px JPEG thumbnails.
    atomic_write_bytes(op.stagingDir / orig_name, request.data);
    const auto thumb_256 = generate_thumbnail_jpeg(request.data, 256U, 86);
    const auto thumb_512 = generate_thumbnail_jpeg(request.data, 512U, 88);
    atomic_write_bytes(op.stagingDir / ".thumbs" / thumb_256_name, thumb_256);
    atomic_write_bytes(op.stagingDir / ".thumbs" / thumb_512_name, thumb_512);

    ArtworkDescriptor desc{};
    desc.role = request.role;
    desc.index = request.index;
    desc.label = request.label;
    desc.subtitle = request.subtitle;
    desc.mimeType = mime;
    desc.width = dims.width;
    desc.height = dims.height;
    desc.byteSize = static_cast<std::uint64_t>(request.data.size());
    desc.sha256 = sha256_hex(request.data);

    auto it = std::find_if(op.record.artworks.begin(), op.record.artworks.end(),
                           [&](const ArtworkDescriptor& a) {
                               return a.role == request.role && a.index == request.index;
                           });
    if (it != op.record.artworks.end()) {
        const std::string old_ext = mime_type_to_extension(it->mimeType);
        const std::string old_name = artwork_original_filename(it->role, it->index, old_ext);
        if (old_name != orig_name) {
            op.removedRelFiles.push_back(old_name);
        }
        *it = desc;
    } else {
        op.record.artworks.push_back(desc);
    }

    op.record.updatedAtIso = current_utc_iso8601();
    op.artworkDirty = true;
    atomic_write_file(op.stagingDir / "disc.json", serialize_json(to_json(op.record)));
    return desc;
}

void LocalLibrary::removeDiscImage(
    const TransactionId& tx,
    std::string_view discUid,
    ArtworkRole role,
    std::uint32_t index) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritable();
    TransactionState& st = requireTransactionLocked(tx);
    StagedDiscOp& op = ensureStagedDiscLocked(st, discUid);

    auto it = std::find_if(op.record.artworks.begin(), op.record.artworks.end(),
                           [&](const ArtworkDescriptor& a) {
                               return a.role == role && a.index == index;
                           });
    if (it == op.record.artworks.end()) {
        throw LibraryError(LibraryErrorKind::NotFound, "Artwork slot not found on disc " + std::string(discUid));
    }

    const std::string ext = mime_type_to_extension(it->mimeType);
    const std::string orig_name = artwork_original_filename(role, index, ext);
    const std::string t256 = artwork_thumbnail_filename(role, index, ArtworkVariant::ThumbnailSmall);
    const std::string t512 = artwork_thumbnail_filename(role, index, ArtworkVariant::ThumbnailMedium);

    std::error_code ec;
    fs::remove(op.stagingDir / orig_name, ec);
    fs::remove(op.stagingDir / ".thumbs" / t256, ec);
    fs::remove(op.stagingDir / ".thumbs" / t512, ec);
    op.removedRelFiles.push_back(orig_name);
    op.removedRelFiles.push_back(".thumbs/" + t256);
    op.removedRelFiles.push_back(".thumbs/" + t512);

    op.record.artworks.erase(it);
    op.record.updatedAtIso = current_utc_iso8601();
    op.artworkDirty = true;
    atomic_write_file(op.stagingDir / "disc.json", serialize_json(to_json(op.record)));
}

void LocalLibrary::deleteDisc(
    const TransactionId& tx,
    std::string_view discUid) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritable();
    TransactionState& st = requireTransactionLocked(tx);
    const std::string key(discUid);

    if (const auto staged_it = st.discOps.find(key);
        staged_it != st.discOps.end() && staged_it->second.isCreate) {
        purgeStagingDirNoThrow(staged_it->second.stagingDir);
        st.discOps.erase(staged_it);
        return;
    }

    const Catalog cat = loadCatalogFromDisk();
    const auto it = cat.discs.find(key);
    if (it == cat.discs.end()) {
        throw LibraryError(LibraryErrorKind::NotFound, "Disc not found: " + key);
    }

    StagedDiscOp op{};
    op.isDelete = true;
    op.observedMetaRevision = it->second.summary.metaRevision;
    op.observedArtworkRevision = it->second.summary.artworkRevision;
    st.discOps[key] = std::move(op);
    persistTxManifest(st);
}

std::string LocalLibrary::putPlaylist(
    const TransactionId& tx,
    const Playlist& playlist) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritable();
    TransactionState& st = requireTransactionLocked(tx);

    Playlist copy = playlist;
    if (copy.summary.playlistId.empty()) {
        copy.summary.playlistId = generate_uuid_v4();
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
    const Catalog cat = loadCatalogFromDisk();
    if (const auto existing_staged = st.playlistOps.find(copy.summary.playlistId);
        existing_staged != st.playlistOps.end()) {
        op.existedAtBase = existing_staged->second.existedAtBase;
        op.observedRevision = existing_staged->second.observedRevision;
    } else if (const auto committed_it = cat.playlists.find(copy.summary.playlistId);
               committed_it != cat.playlists.end()) {
        op.existedAtBase = true;
        op.observedRevision = committed_it->second.summary.revision;
    }
    const std::string id = copy.summary.playlistId;
    op.playlist = std::move(copy);
    st.playlistOps[id] = std::move(op);
    return id;
}

void LocalLibrary::deletePlaylist(
    const TransactionId& tx,
    std::string_view playlistId) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritable();
    TransactionState& st = requireTransactionLocked(tx);
    const std::string key(playlistId);

    const Catalog cat = loadCatalogFromDisk();
    const auto committed_it = cat.playlists.find(key);
    if (committed_it == cat.playlists.end()) {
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

std::string LocalLibrary::allocateUniqueDiscRelDir(
    const Catalog& catalog,
    const std::map<std::string, std::string>& reserved_rel_dirs,
    const DiscRecord& record) const {
    std::set<std::string> used;
    for (const auto& [uid, entry] : catalog.discs) {
        (void)uid;
        used.insert(entry.relDir);
    }
    for (const auto& [uid, rel] : reserved_rel_dirs) {
        (void)uid;
        used.insert(rel);
    }

    const std::string artist = sanitize_path_component(record.discMetadata.performer, "Unknown Artist");
    std::string album_base = record.discMetadata.releaseYear.has_value()
        ? (std::to_string(*record.discMetadata.releaseYear) + " - " +
           (record.discMetadata.title.empty() ? "Unknown Album" : record.discMetadata.title))
        : (record.discMetadata.title.empty() ? "Unknown Album" : record.discMetadata.title);
    if (!record.edition.empty()) {
        album_base += " (" + record.edition + ")";
    }

    const std::string album_dir = sanitize_path_component(album_base, "Unknown Album");
    std::string candidate = artist + "/" + album_dir;
    std::error_code ec;
    if (used.find(candidate) == used.end() && !fs::exists(root_path_ / candidate, ec)) {
        return candidate;
    }

    // Disambiguate folder collision deterministically using short DiscUid prefix.
    const std::string short_uid = record.discUid.substr(0, 8);
    candidate = artist + "/" + sanitize_path_component(album_base + " [" + short_uid + "]", short_uid);
    int suffix = 2;
    while (used.find(candidate) != used.end() || fs::exists(root_path_ / candidate, ec)) {
        candidate = artist + "/" +
                    sanitize_path_component(album_base + " [" + short_uid + "-" + std::to_string(suffix++) + "]",
                                            short_uid);
    }
    return candidate;
}

std::string LocalLibrary::allocatePlaylistRelPath(const Playlist& playlist) const {
    const std::string slug = sanitize_path_component(playlist.summary.name, "playlist");
    const std::string short_id = playlist.summary.playlistId.size() >= 8
        ? playlist.summary.playlistId.substr(0, 8)
        : playlist.summary.playlistId;
    return "Playlists/" + slug + "__" + short_id + ".json";
}

void LocalLibrary::validateStagedDiscSource(
    const StagedDiscOp& op,
    const CatalogDiscEntry* existing) const {
    if (op.record.kind == DiscKind::MetadataOnly) {
        return;
    }
    if (op.record.formats.empty()) {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "CDDA disc must register at least one DiscDataFormat before commit: " + op.record.discUid);
    }

    const fs::path committed_dir = existing ? (root_path_ / existing->relDir) : fs::path{};
    for (const auto& fmt : op.record.formats) {
        LibraryStreamOpener opener = [&](std::string_view logical)
            -> std::shared_ptr<ILibraryRandomAccessStream> {
            validate_logical_filename(logical);
            const fs::path staged = op.stagingDir / std::string(logical);
            std::error_code ec;
            if (fs::exists(staged, ec) && fs::is_regular_file(staged, ec)) {
                return std::make_shared<LocalFileRandomAccessStream>(staged, std::string(logical));
            }
            if (!committed_dir.empty()) {
                const fs::path comm = committed_dir / std::string(logical);
                if (fs::exists(comm, ec) && fs::is_regular_file(comm, ec)) {
                    return std::make_shared<LocalFileRandomAccessStream>(comm, std::string(logical));
                }
            }
            return nullptr;
        };

        try {
            auto src = open_image_source(fmt.descriptorFilename, opener);
            if (!op.record.tracks.empty() &&
                src->getTracks().size() != op.record.tracks.size()) {
                throw LibraryError(
                    LibraryErrorKind::CorruptData,
                    "Staged image track count mismatch for disc " + op.record.discUid);
            }
            if (op.record.discInfo.endLba > 0 &&
                src->getDiscInfo().endLba != op.record.discInfo.endLba) {
                throw LibraryError(
                    LibraryErrorKind::CorruptData,
                    "Staged image lead-out LBA mismatch for disc " + op.record.discUid);
            }
        } catch (const LibraryError&) {
            throw;
        } catch (const std::exception& ex) {
            throw LibraryError(
                LibraryErrorKind::CorruptData,
                "Staged disc validation failed for " + op.record.discUid + ": " + ex.what());
        }
    }
}

void LocalLibrary::purgeStagingDirNoThrow(const fs::path& dir) noexcept {
    if (dir.empty()) return;
    std::error_code ec;
    fs::remove_all(dir, ec);
}

std::uint64_t LocalLibrary::commitTransaction(const TransactionId& tx) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureWritable();
    const auto tx_it = transactions_.find(tx.value);
    if (tx_it == transactions_.end()) {
        throw LibraryError(
            LibraryErrorKind::TransactionClosed,
            "Transaction is not active: " + tx.value);
    }
    TransactionState st = std::move(tx_it->second);
    transactions_.erase(tx_it);

    struct StagingCleanupGuard {
        LocalLibrary* self;
        fs::path dir;
        ~StagingCleanupGuard() { self->purgeStagingDirNoThrow(dir); }
    } cleanup{this, st.stagingDir};

    FlockGuard flock(lockPath());
    Catalog latest = loadCatalogFromDisk(true);

    // 1. Validate completeness, atomic deduplication, and optimistic concurrency conflicts.
    for (const auto& [uid, op] : st.discOps) {
        if (op.isCreate) {
            checkDiscUniqueness(
                latest,
                uid,
                op.record.tocSignature,
                op.record.edition,
                op.allowDuplicateToc);
            validateStagedDiscSource(op, nullptr);
        } else {
            const auto cur = latest.discs.find(uid);
            if (cur == latest.discs.end()) {
                throw LibraryError(
                    LibraryErrorKind::TransactionConflict,
                    "Disc was deleted by a concurrent transaction: " + uid,
                    uid);
            }
            if (cur->second.summary.metaRevision != op.observedMetaRevision ||
                cur->second.summary.artworkRevision != op.observedArtworkRevision) {
                throw LibraryError(
                    LibraryErrorKind::TransactionConflict,
                    "Disc was modified by a concurrent transaction: " + uid,
                    uid);
            }
            if (!op.isDelete) {
                validateStagedDiscSource(op, &cur->second);
            }
        }
    }

    for (const auto& [id, op] : st.playlistOps) {
        const auto cur = latest.playlists.find(id);
        if (op.existedAtBase) {
            if (cur == latest.playlists.end() || cur->second.summary.revision != op.observedRevision) {
                throw LibraryError(
                    LibraryErrorKind::TransactionConflict,
                    "Playlist was modified or deleted concurrently: " + id,
                    id);
            }
        } else if (!op.isDelete && cur != latest.playlists.end()) {
            throw LibraryError(
                LibraryErrorKind::TransactionConflict,
                "Playlist was created concurrently: " + id,
                id);
        }
    }

    // 2. Publish staged disc & playlist changes.
    std::map<std::string, std::string> reserved_rel_dirs;
    std::vector<fs::path> dirs_to_delete_after_catalog_swap;

    for (auto& [uid, op] : st.discOps) {
        if (op.isDelete) {
            const auto cur = latest.discs.find(uid);
            if (cur != latest.discs.end()) {
                dirs_to_delete_after_catalog_swap.push_back(root_path_ / cur->second.relDir);
                latest.discs.erase(cur);
            }
            continue;
        }

        if (op.isCreate) {
            const std::string rel_dir = allocateUniqueDiscRelDir(latest, reserved_rel_dirs, op.record);
            reserved_rel_dirs[uid] = rel_dir;
            const fs::path target_dir = root_path_ / rel_dir;
            std::error_code ec;
            fs::create_directories(target_dir.parent_path(), ec);
            atomic_write_file(op.stagingDir / "disc.json", serialize_json(to_json(op.record)));

            fs::rename(op.stagingDir, target_dir, ec);
            if (ec) {
                // Fallback across filesystems if needed.
                ec.clear();
                fs::create_directories(target_dir, ec);
                for (const auto& entry : fs::recursive_directory_iterator(op.stagingDir, ec)) {
                    const fs::path rel = fs::relative(entry.path(), op.stagingDir, ec);
                    const fs::path dst = target_dir / rel;
                    if (entry.is_directory(ec)) {
                        fs::create_directories(dst, ec);
                    } else if (entry.is_regular_file(ec)) {
                        copy_file_fsync(entry.path(), dst);
                    }
                }
            }

            latest.discs[uid] = CatalogDiscEntry{
                .relDir = rel_dir,
                .summary = make_disc_summary(op.record),
            };
        } else {
            auto& cur = latest.discs.at(uid);
            const fs::path target_dir = root_path_ / cur.relDir;
            if (op.metaDirty) {
                op.record.metaRevision = op.observedMetaRevision + 1;
            }
            if (op.artworkDirty) {
                op.record.artworkRevision = op.observedArtworkRevision + 1;
            }

            // Copy all newly staged files atomically over target_dir.
            std::error_code ec;
            for (const auto& entry : fs::recursive_directory_iterator(op.stagingDir, ec)) {
                const fs::path rel = fs::relative(entry.path(), op.stagingDir, ec);
                if (rel == "disc.json") {
                    continue; // Write authoritative updated disc.json last.
                }
                const fs::path dst = target_dir / rel;
                if (entry.is_directory(ec)) {
                    fs::create_directories(dst, ec);
                } else if (entry.is_regular_file(ec)) {
                    copy_file_fsync(entry.path(), dst);
                }
            }
            for (const auto& rm_rel : op.removedRelFiles) {
                fs::remove(target_dir / rm_rel, ec);
            }

            // Safe CUE metadata export (preserving FILE/TRACK/INDEX/PREGAP layout verbatim).
            if (op.metaDirty) {
                MetadataRecord meta_rec{};
                meta_rec.disc = op.record.discMetadata;
                meta_rec.tracks = op.record.trackMetadata;
                for (const auto& fmt : op.record.formats) {
                    if (fmt.descriptor == DescriptorFormat::Cue) {
                        const fs::path cue_file = target_dir / fmt.descriptorFilename;
                        if (fs::exists(cue_file, ec)) {
                            const std::string orig = read_text_file_or_throw(cue_file);
                            const std::string updated =
                                MetadataStore::updateCueContentWithMetadata(orig, meta_rec);
                            atomic_write_file(cue_file, updated);
                        }
                    }
                }
            }

            atomic_write_file(target_dir / "disc.json", serialize_json(to_json(op.record)));
            cur.summary = make_disc_summary(op.record);
        }
    }

    for (auto& [id, op] : st.playlistOps) {
        if (op.isDelete) {
            const auto cur = latest.playlists.find(id);
            if (cur != latest.playlists.end()) {
                std::error_code ec;
                fs::remove(root_path_ / cur->second.relPath, ec);
                latest.playlists.erase(cur);
            }
            continue;
        }
        op.playlist.summary.revision = op.existedAtBase ? (op.observedRevision + 1) : 1;
        const std::string rel_path = op.existedAtBase
            ? latest.playlists.at(id).relPath
            : allocatePlaylistRelPath(op.playlist);
        atomic_write_file(root_path_ / rel_path, serialize_json(to_json(op.playlist)));
        latest.playlists[id] = CatalogPlaylistEntry{
            .relPath = rel_path,
            .summary = op.playlist.summary,
        };
    }

    // 3. Atomically swap catalog.json.
    latest.catalogRevision += 1;
    saveCatalogToDisk(latest);
    info_.catalogRevision = latest.catalogRevision;

    // 4. Clean up deleted disc directories (only after catalog.json points away from them).
    for (const auto& del_dir : dirs_to_delete_after_catalog_swap) {
        std::error_code ec;
        fs::remove_all(del_dir, ec);
        remove_empty_parent_if_inside(del_dir.parent_path(), root_path_);
    }

    return latest.catalogRevision;
}

void LocalLibrary::abortTransaction(const TransactionId& tx) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = transactions_.find(tx.value);
    if (it != transactions_.end()) {
        purgeStagingDirNoThrow(it->second.stagingDir);
        transactions_.erase(it);
    }
}

} // namespace mycds::library
