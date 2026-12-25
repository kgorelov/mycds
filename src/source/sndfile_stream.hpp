#pragma once

#include "library/random_access_stream.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace mycds {

/// Returns true if the filename extension corresponds to an audio container
/// supported by libsndfile (FLAC, WAV, AIFF, OGG, WV).
[[nodiscard]] bool is_sndfile_extension(std::string_view logical_filename) noexcept;

struct SndfileTags {
    std::string title{};
    std::string artist{};
    std::string album{};
    std::string date{};
    std::string genre{};
    std::optional<int> trackNumber{};
};

/// Reads basic metadata tags (TITLE, ARTIST, ALBUM, DATE, GENRE, TRACKNUMBER)
/// from an audio file via libsndfile. Returns empty tags on failure or if
/// libsndfile support is unavailable.
[[nodiscard]] SndfileTags read_sndfile_tags(const std::filesystem::path& audio_path);

/// Wraps an encoded audio ILibraryRandomAccessStream (e.g. FLAC/WAV/AIFF) via
/// libsndfile's sf_open_virtual() and exposes canonical Red Book PCM
/// (44,100 Hz, S16LE, 2-channel stereo interleaved) as an ILibraryRandomAccessStream.
///
/// Throws DiscSourceError(CorruptImage / OpenFailed) if libsndfile support is
/// unavailable at build time or if the stream format does not match Red Book CD-DA.
[[nodiscard]] std::shared_ptr<library::ILibraryRandomAccessStream> open_sndfile_pcm_stream(
    std::shared_ptr<library::ILibraryRandomAccessStream> encoded_stream);

} // namespace mycds
