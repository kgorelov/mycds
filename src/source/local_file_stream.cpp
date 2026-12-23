#include "source/local_file_stream.hpp"

#include "library/library_error.hpp"

#include <cerrno>
#include <cstring>
#include <limits>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace mycds {

LocalFileRandomAccessStream::LocalFileRandomAccessStream(
    const std::filesystem::path& file_path,
    std::string logical_name)
    : logical_name_(logical_name.empty() ? file_path.filename().string() : std::move(logical_name)) {
    const int fd = ::open(file_path.c_str(), O_RDONLY);
    if (fd < 0) {
        const int err = errno;
        throw library::LibraryError(
            (err == ENOENT) ? library::LibraryErrorKind::NotFound : library::LibraryErrorKind::IoError,
            "Failed to open local file '" + file_path.string() + "': " + std::strerror(err));
    }

    struct stat st{};
    if (::fstat(fd, &st) != 0) {
        const int err = errno;
        (void)::close(fd);
        throw library::LibraryError(
            library::LibraryErrorKind::IoError,
            "Failed to stat local file '" + file_path.string() + "': " + std::strerror(err));
    }
    if (!S_ISREG(st.st_mode)) {
        (void)::close(fd);
        throw library::LibraryError(
            library::LibraryErrorKind::InvalidArgument,
            "Path is not a regular file: '" + file_path.string() + "'");
    }

    fd_ = fd;
    size_ = static_cast<std::uint64_t>(st.st_size);
}

LocalFileRandomAccessStream::~LocalFileRandomAccessStream() {
    if (fd_ >= 0) {
        (void)::close(fd_);
        fd_ = -1;
    }
}

std::string LocalFileRandomAccessStream::logicalName() const {
    return logical_name_;
}

std::uint64_t LocalFileRandomAccessStream::size() const noexcept {
    return size_;
}

std::size_t LocalFileRandomAccessStream::readAt(
    std::uint64_t byteOffset,
    std::span<std::byte> destination) {
    if (fd_ < 0 || destination.empty() || byteOffset >= size_) {
        return 0;
    }
    if (byteOffset > static_cast<std::uint64_t>(std::numeric_limits<off_t>::max())) {
        throw library::LibraryError(
            library::LibraryErrorKind::InvalidArgument,
            "Read offset exceeds POSIX off_t range for '" + logical_name_ + "'");
    }

    std::size_t total_read = 0;
    auto* buf = reinterpret_cast<char*>(destination.data());
    while (total_read < destination.size()) {
        const std::uint64_t cur_offset = byteOffset + static_cast<std::uint64_t>(total_read);
        if (cur_offset >= size_) {
            break;
        }
        const std::size_t remaining = destination.size() - total_read;
        const ssize_t n = ::pread(fd_, buf + total_read, remaining, static_cast<off_t>(cur_offset));
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw library::LibraryError(
                library::LibraryErrorKind::IoError,
                "pread failed on '" + logical_name_ + "': " + std::strerror(errno));
        }
        if (n == 0) {
            break;
        }
        total_read += static_cast<std::size_t>(n);
    }
    return total_read;
}

} // namespace mycds
