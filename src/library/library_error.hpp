#pragma once

#include <stdexcept>
#include <string>
#include <utility>

namespace mycds::library {

enum class LibraryErrorKind {
    NotFound,             // DiscUid, PlaylistId, Artwork, or Stream file does not exist
    AlreadyExists,        // Duplicate disc (matching DiscUid or tocSignature) rejected
    Offline,              // Removable drive unmounted or remote endpoint unreachable
    ReadOnly,             // Write transaction attempted on a read-only library
    InvalidArgument,      // Malformed metadata, unsupported image format, out-of-bounds offset
    CorruptData,          // Checksum mismatch, truncated audio backing file, invalid JSON manifest
    TransactionConflict,  // Optimistic concurrency conflict against concurrent commit
    TransactionClosed,    // Operation on already committed or aborted transaction
    Cancelled,            // Operation cancelled by caller (e.g. Stop pressed during import/rip)
    IoError               // Underlying filesystem or network transport failure
};

class LibraryError : public std::runtime_error {
public:
    LibraryError(
        LibraryErrorKind kind,
        std::string message,
        std::string conflictingEntityId = {})
        : std::runtime_error(std::move(message)),
          kind_(kind),
          conflicting_entity_id_(std::move(conflictingEntityId)) {}

    [[nodiscard]] LibraryErrorKind kind() const noexcept { return kind_; }

    /// Populated on AlreadyExists / TransactionConflict (e.g. existing DiscUid in catalog).
    [[nodiscard]] const std::string& conflictingEntityId() const noexcept {
        return conflicting_entity_id_;
    }

private:
    LibraryErrorKind kind_;
    std::string conflicting_entity_id_;
};

} // namespace mycds::library
