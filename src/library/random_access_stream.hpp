#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace mycds::library {

class ILibraryRandomAccessStream {
public:
    virtual ~ILibraryRandomAccessStream() = default;

    /// Logical identifier / filename (used by libMirage get_filename() and extension probing).
    [[nodiscard]] virtual std::string logicalName() const = 0;

    /// Exact byte size in O(1) without streaming to EOF.
    [[nodiscard]] virtual std::uint64_t size() const noexcept = 0;

    /// Stateless positional read: reads up to destination.size() bytes starting at byteOffset.
    /// Returns 0 at EOF; throws LibraryError(IoError / Offline) on read failure.
    /// Thread-safe for concurrent non-mutating reads.
    virtual std::size_t readAt(
        std::uint64_t byteOffset,
        std::span<std::byte> destination) = 0;
};

} // namespace mycds::library
