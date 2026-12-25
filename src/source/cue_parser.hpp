#pragma once

#include "domain/disc_info.hpp"
#include "domain/disc_metadata.hpp"
#include "domain/track_info.hpp"
#include "library/random_access_stream.hpp"
#include "source/local_file_stream.hpp"

#include <cstdint>
#include <filesystem>
#include <istream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace mycds {

enum class CueFileType {
    Binary,
    Motorola
};

struct CueTrackStorage {
    int trackNumber{};
    TrackType trackType{TrackType::Unknown};
    std::string modeString{};
    std::filesystem::path filePath{};
    std::shared_ptr<library::ILibraryRandomAccessStream> stream{};
    CueFileType fileType{CueFileType::Binary};
    bool swapAudioBytes{false};
    std::uint32_t sectorByteSize{2352};

    std::int64_t syntheticPregapStartLba{0};
    std::int64_t syntheticPregapLength{0};

    std::int64_t fileBackedStartLba{0};
    std::int64_t fileBackedLength{0};
    std::uint64_t fileByteOffset{0};

    std::int64_t syntheticPostgapStartLba{0};
    std::int64_t syntheticPostgapLength{0};
};

struct ParsedCueSheet {
    DiscLayout layout{};
    std::vector<CueTrackStorage> trackStorages{};
};

ParsedCueSheet parse_cue_file(const std::filesystem::path& cue_path);

ParsedCueSheet parse_cue_stream(
    std::istream& input,
    const std::filesystem::path& base_dir,
    const std::string& source_path_label = "<stream>");

ParsedCueSheet parse_cue_stream_with_opener(
    std::istream& input,
    const std::string& source_path_label,
    const LibraryStreamOpener& stream_opener);

ParsedCueSheet parse_cue_from_stream_opener(
    std::string_view cue_logical_name,
    const LibraryStreamOpener& stream_opener);

/// Returns sorted supported audio files (recognized by is_sndfile_extension())
/// directly inside `dir` (non-recursive).
[[nodiscard]] std::vector<std::filesystem::path> list_directory_audio_files(
    const std::filesystem::path& dir);

/// Reconstructs an in-memory multi-file CUE sheet string from audio files in `dir`,
/// reading embedded tags via libsndfile when available.
/// Throws std::runtime_error if `dir` does not exist or contains no supported audio files.
[[nodiscard]] std::string build_cue_text_from_directory(const std::filesystem::path& dir);

} // namespace mycds
