#pragma once

#include "domain/disc_info.hpp"
#include "domain/disc_metadata.hpp"
#include "domain/track_info.hpp"
#include "library/library_types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mycds::library {

/// Fixed UUIDv5 namespace for deriving deterministic MyCDs DiscUid identifiers.
inline constexpr std::string_view kMyCdsDiscNamespace =
    "8c7f3e42-9b14-4d6e-a501-2d8f7e6c9a10";

/// Computes SHA-256 digest bytes over arbitrary input data.
[[nodiscard]] std::array<std::uint8_t, 32> sha256_bytes(std::span<const std::byte> data) noexcept;

/// Computes lowercase 64-char hex SHA-256 digest over arbitrary bytes or UTF-8 string.
[[nodiscard]] std::string sha256_hex(std::span<const std::byte> data);
[[nodiscard]] std::string sha256_hex(std::string_view text);

/// Computes RFC 4122/9562 UUIDv5 (SHA-1) in canonical lowercase 36-char format.
/// Throws LibraryError(InvalidArgument) if namespace_uuid is not a valid UUID string.
[[nodiscard]] std::string uuid_v5(std::string_view namespace_uuid, std::string_view name);

/// Returns true if `value` is a valid canonical 36-character UUID string.
[[nodiscard]] bool is_valid_uuid(std::string_view value) noexcept;

/// Trims leading/trailing whitespace, collapses internal ASCII whitespace runs,
/// and case-folds UTF-8 text (ASCII, Latin-1/Extended-A, Greek, Cyrillic).
[[nodiscard]] std::string normalize_edition(std::string_view edition);

/// Computes canonical SHA-256 TOC signature for Red Book CD-DA layouts.
/// Format:
///   SHA-256("mycds-toc-v1:<firstTrack>:<lastTrack>:<endLba>:<num>,<type>,<index01Lba>...")
/// Invariant across optical drives and .toc/.bin vs .cue/.img vs .cue/.flac representations.
[[nodiscard]] std::string compute_toc_signature(
    const mycds::DiscInfo& disc_info,
    const std::vector<mycds::TrackInfo>& tracks);

/// Computes canonical SHA-256 signature for MetadataOnly discs (mock/test fixtures).
[[nodiscard]] std::string compute_metadata_only_toc_signature(
    const std::vector<mycds::TrackInfo>& tracks,
    const mycds::DiscMetadata& disc_metadata,
    const std::vector<mycds::TrackMetadata>& track_metadata = {});

/// Dispatches to CD-DA or MetadataOnly TOC signature computation based on `kind`.
[[nodiscard]] std::string compute_toc_signature(
    DiscKind kind,
    const mycds::DiscInfo& disc_info,
    const std::vector<mycds::TrackInfo>& tracks,
    const mycds::DiscMetadata& disc_metadata = {},
    const std::vector<mycds::TrackMetadata>& track_metadata = {});

/// Computes deterministic UUIDv5 DiscUid from canonical tocSignature and optional edition:
///   UUIDv5(kMyCdsDiscNamespace, tocSignature + "\0" + normalize_edition(edition))
[[nodiscard]] std::string compute_disc_uid(
    std::string_view toc_signature,
    std::string_view edition = {});

/// Convenience overload computing tocSignature and deterministic DiscUid from DiscCreateParams.
[[nodiscard]] std::string compute_disc_uid(const DiscCreateParams& params);

} // namespace mycds::library
