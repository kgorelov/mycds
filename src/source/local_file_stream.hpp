#pragma once

#include "library/random_access_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace mycds {

/// Factory callback that opens a logical filename (descriptor or companion audio/data file)
/// as a stateless ILibraryRandomAccessStream.
using LibraryStreamOpener =
    std::function<std::shared_ptr<library::ILibraryRandomAccessStream>(std::string_view logical_filename)>;

/// POSIX pread()-backed implementation of ILibraryRandomAccessStream for local files.
/// Thread-safe for concurrent positional reads without mutating a shared file offset.
class LocalFileRandomAccessStream final : public library::ILibraryRandomAccessStream {
public:
    explicit LocalFileRandomAccessStream(
        const std::filesystem::path& file_path,
        std::string logical_name = {});
    ~LocalFileRandomAccessStream() override;

    LocalFileRandomAccessStream(const LocalFileRandomAccessStream&) = delete;
    LocalFileRandomAccessStream& operator=(const LocalFileRandomAccessStream&) = delete;

    [[nodiscard]] std::string logicalName() const override;
    [[nodiscard]] std::uint64_t size() const noexcept override;
    std::size_t readAt(
        std::uint64_t byteOffset,
        std::span<std::byte> destination) override;

private:
    int fd_{-1};
    std::string logical_name_{};
    std::uint64_t size_{0};
};

} // namespace mycds
