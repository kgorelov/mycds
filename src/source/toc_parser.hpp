#pragma once

#include "source/cue_parser.hpp"
#include "source/local_file_stream.hpp"

#include <istream>
#include <string>
#include <string_view>

namespace mycds {

/// Parses a cdrdao .toc descriptor from a stream using a virtual LibraryStreamOpener
/// (zero OS filesystem calls and zero libMirage dependency).
///
/// Reuses ParsedCueSheet / CueTrackStorage so raw PCM (.bin/.img) and libsndfile-decoded
/// audio (.flac/.wav/.aiff) share one canonical sector-reading pipeline.
[[nodiscard]] ParsedCueSheet parse_toc_stream_with_opener(
    std::istream& input,
    const std::string& source_path_label,
    const LibraryStreamOpener& stream_opener);

/// Opens and parses a cdrdao .toc descriptor through `stream_opener`.
[[nodiscard]] ParsedCueSheet parse_toc_from_stream_opener(
    std::string_view toc_logical_name,
    const LibraryStreamOpener& stream_opener);

} // namespace mycds
