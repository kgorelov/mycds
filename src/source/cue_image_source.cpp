#include "source/cue_image_source.hpp"

#include "domain/audio_format.hpp"
#include "source/local_file_stream.hpp"
#include "source/sndfile_stream.hpp"

#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>
#include <utility>

namespace mycds {

namespace {

ParsedCueSheet parse_cue_file_or_throw_source_error(const std::filesystem::path& cue_path) {
    try {
        ParsedCueSheet parsed = parse_cue_file(cue_path);
        // Open one persistent POSIX pread()-backed stream per distinct backing file,
        // eliminating per-chunk std::ifstream open/close overhead during playback.
        std::map<std::filesystem::path, std::shared_ptr<library::ILibraryRandomAccessStream>> cache;
        for (auto& storage : parsed.trackStorages) {
            if (storage.fileBackedLength <= 0 || storage.stream) {
                continue;
            }
            auto it = cache.find(storage.filePath);
            if (it == cache.end()) {
                std::shared_ptr<library::ILibraryRandomAccessStream> stream =
                    std::make_shared<LocalFileRandomAccessStream>(storage.filePath);
                if (is_sndfile_extension(storage.filePath.string())) {
                    stream = open_sndfile_pcm_stream(std::move(stream));
                }
                it = cache.emplace(storage.filePath, std::move(stream)).first;
            }
            storage.stream = it->second;
        }
        return parsed;
    } catch (const DiscSourceError&) {
        throw;
    } catch (const std::exception& ex) {
        throw DiscSourceError(DiscSourceErrorKind::CorruptImage, ex.what());
    }
}

ParsedCueSheet parse_cue_virtual_or_throw_source_error(
    const std::string& cue_logical_name,
    const LibraryStreamOpener& stream_opener) {
    if (!stream_opener) {
        throw DiscSourceError(
            DiscSourceErrorKind::OpenFailed,
            "CueImageSource requires a non-null LibraryStreamOpener");
    }
    try {
        return parse_cue_from_stream_opener(cue_logical_name, stream_opener);
    } catch (const DiscSourceError&) {
        throw;
    } catch (const std::exception& ex) {
        throw DiscSourceError(DiscSourceErrorKind::CorruptImage, ex.what());
    }
}

} // namespace

CueImageSource::CueImageSource(const std::filesystem::path& cue_path)
    : parsed_(parse_cue_file_or_throw_source_error(cue_path)) {}

CueImageSource::CueImageSource(ParsedCueSheet parsed)
    : parsed_(std::move(parsed)) {}

CueImageSource::CueImageSource(
    std::string descriptor_logical_name,
    LibraryStreamOpener stream_opener)
    : parsed_(parse_cue_virtual_or_throw_source_error(descriptor_logical_name, stream_opener)) {}

std::string CueImageSource::getSourceKind() const {
    return parsed_.layout.sourceKind;
}

std::string CueImageSource::getSourcePath() const {
    return parsed_.layout.sourcePath;
}

DiscInfo CueImageSource::getDiscInfo() const {
    return parsed_.layout.discInfo;
}

std::vector<TrackInfo> CueImageSource::getTracks() const {
    return parsed_.layout.tracks;
}

DiscMetadata CueImageSource::getDiscMetadata() const {
    return parsed_.layout.discMetadata;
}

std::vector<TrackMetadata> CueImageSource::getTrackMetadata() const {
    return parsed_.layout.trackMetadata;
}

std::size_t CueImageSource::readAudioSectors(
    std::int64_t startLba,
    std::uint32_t sectorCount,
    std::span<std::byte> destination) {
    const std::size_t required_bytes =
        static_cast<std::size_t>(sectorCount) * AudioFormat::kBytesPerSector;
    if (destination.size() < required_bytes) {
        throw std::invalid_argument(
            "Destination buffer too small for requested sectorCount");
    }
    if (sectorCount == 0) {
        return 0;
    }

    const auto& dinfo = parsed_.layout.discInfo;
    if (startLba < dinfo.startLba || startLba > dinfo.endLba ||
        static_cast<std::int64_t>(sectorCount) > (dinfo.endLba - startLba)) {
        throw DiscOutOfRangeError(
            "Requested LBA range starting at " + std::to_string(startLba) +
            " (count=" + std::to_string(sectorCount) + ") is outside CUE disc bounds [" +
            std::to_string(dinfo.startLba) + ", " + std::to_string(dinfo.endLba) + ")");
    }
    const std::int64_t endLba = startLba + static_cast<std::int64_t>(sectorCount);

    std::memset(destination.data(), 0, required_bytes);

    std::int64_t cursor_lba = startLba;
    std::size_t out_byte_offset = 0;

    while (cursor_lba < endLba) {
        const TrackInfo* found_track = nullptr;
        const CueTrackStorage* found_storage = nullptr;

        for (std::size_t i = 0; i < parsed_.layout.tracks.size(); ++i) {
            const auto& trk = parsed_.layout.tracks[i];
            if (cursor_lba >= trk.startLba && cursor_lba < trk.endLba) {
                found_track = &trk;
                found_storage = &parsed_.trackStorages[i];
                break;
            }
        }

        if (!found_track || !found_storage) {
            throw DiscSourceError(
                DiscSourceErrorKind::ReadFailed,
                "No track found covering LBA " + std::to_string(cursor_lba));
        }

        if (found_track->type != TrackType::Audio) {
            throw DiscSourceError(
                DiscSourceErrorKind::NonAudioTrack,
                "Cannot read audio sectors from non-audio track " +
                    std::to_string(found_track->number) + " at LBA " +
                    std::to_string(cursor_lba));
        }

        const std::int64_t syn_pre_end =
            found_storage->syntheticPregapStartLba + found_storage->syntheticPregapLength;
        if (found_storage->syntheticPregapLength > 0 && cursor_lba < syn_pre_end) {
            const std::int64_t run = std::min(endLba, syn_pre_end) - cursor_lba;
            out_byte_offset += static_cast<std::size_t>(run) * AudioFormat::kBytesPerSector;
            cursor_lba += run;
            continue;
        }

        const std::int64_t file_end =
            found_storage->fileBackedStartLba + found_storage->fileBackedLength;
        if (cursor_lba >= found_storage->fileBackedStartLba && cursor_lba < file_end) {
            const std::int64_t run = std::min(endLba, file_end) - cursor_lba;
            const std::int64_t sector_offset_in_track =
                cursor_lba - found_storage->fileBackedStartLba;
            const std::uint64_t byte_pos =
                found_storage->fileByteOffset +
                static_cast<std::uint64_t>(sector_offset_in_track) * AudioFormat::kBytesPerSector;
            const std::size_t bytes_to_read =
                static_cast<std::size_t>(run) * AudioFormat::kBytesPerSector;

            if (!found_storage->stream) {
                throw DiscSourceError(
                    DiscSourceErrorKind::ReadFailed,
                    "No open backing stream for image file '" +
                        found_storage->filePath.string() + "'");
            }

            std::size_t total_read = 0;
            try {
                while (total_read < bytes_to_read) {
                    const std::size_t n = found_storage->stream->readAt(
                        byte_pos + static_cast<std::uint64_t>(total_read),
                        destination.subspan(out_byte_offset + total_read, bytes_to_read - total_read));
                    if (n == 0) {
                        break;
                    }
                    total_read += n;
                }
            } catch (const std::exception& ex) {
                throw DiscSourceError(
                    DiscSourceErrorKind::ReadFailed,
                    "Read failed on image file '" + found_storage->filePath.string() +
                        "' at LBA " + std::to_string(cursor_lba) + ": " + ex.what());
            }
            if (total_read != bytes_to_read) {
                throw DiscSourceError(
                    DiscSourceErrorKind::ReadFailed,
                    "Short read from image file '" +
                        found_storage->filePath.string() + "' at LBA " +
                        std::to_string(cursor_lba));
            }

            if (found_storage->swapAudioBytes) {
                swap_pcm16_byte_order(destination.subspan(out_byte_offset, bytes_to_read));
            }

            out_byte_offset += bytes_to_read;
            cursor_lba += run;
            continue;
        }

        const std::int64_t syn_post_end =
            found_storage->syntheticPostgapStartLba + found_storage->syntheticPostgapLength;
        if (found_storage->syntheticPostgapLength > 0 && cursor_lba < syn_post_end) {
            const std::int64_t run = std::min(endLba, syn_post_end) - cursor_lba;
            out_byte_offset += static_cast<std::size_t>(run) * AudioFormat::kBytesPerSector;
            cursor_lba += run;
            continue;
        }

        throw DiscSourceError(
            DiscSourceErrorKind::ReadFailed,
            "Internal layout error at LBA " + std::to_string(cursor_lba));
    }

    return required_bytes;
}

std::vector<std::byte> CueImageSource::readAudioSectors(
    std::int64_t startLba,
    std::uint32_t sectorCount) {
    if (sectorCount == 0) {
        return {};
    }
    std::vector<std::byte> output(
        static_cast<std::size_t>(sectorCount) * AudioFormat::kBytesPerSector);
    readAudioSectors(startLba, sectorCount, output);
    return output;
}

} // namespace mycds
