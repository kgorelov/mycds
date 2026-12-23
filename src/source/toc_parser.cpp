#include "source/toc_parser.hpp"

#include "domain/audio_format.hpp"
#include "source/disc_source.hpp"
#include "source/sndfile_stream.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace mycds {

namespace {

std::string to_upper_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const unsigned char c : sv) {
        out.push_back(static_cast<char>(std::toupper(c)));
    }
    return out;
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const unsigned char c : sv) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

std::string trim_ws(std::string_view sv) {
    std::size_t first = 0;
    while (first < sv.size() && std::isspace(static_cast<unsigned char>(sv[first]))) {
        ++first;
    }
    std::size_t last = sv.size();
    while (last > first && std::isspace(static_cast<unsigned char>(sv[last - 1U]))) {
        --last;
    }
    return std::string(sv.substr(first, last - first));
}

bool has_extension(std::string_view filename, std::string_view ext_lower) {
    const std::string lower = to_lower_ascii(filename);
    if (lower.size() < ext_lower.size()) {
        return false;
    }
    return lower.compare(lower.size() - ext_lower.size(), ext_lower.size(), ext_lower) == 0;
}

std::string strip_line_comment(std::string_view line) {
    bool in_quotes = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '\\' && in_quotes && i + 1U < line.size()) {
            ++i;
            continue;
        }
        if (c == '"') {
            in_quotes = !in_quotes;
            continue;
        }
        if (!in_quotes && c == '/' && i + 1U < line.size() && line[i + 1U] == '/') {
            return std::string(line.substr(0, i));
        }
    }
    return std::string(line);
}

struct Token {
    std::string value{};
    bool quoted{false};
};

std::vector<Token> tokenize_toc_line(std::string_view line, const std::string& label, int line_num) {
    std::vector<Token> tokens;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) {
            ++i;
        }
        if (i >= line.size()) {
            break;
        }
        if (line[i] == '{' || line[i] == '}') {
            tokens.push_back(Token{std::string(1, line[i]), false});
            ++i;
            continue;
        }
        if (line[i] == '"') {
            ++i;
            std::string val;
            bool closed = false;
            while (i < line.size()) {
                const char c = line[i++];
                if (c == '\\' && i < line.size()) {
                    const char esc = line[i++];
                    switch (esc) {
                        case 'n': val.push_back('\n'); break;
                        case 't': val.push_back('\t'); break;
                        case 'r': val.push_back('\r'); break;
                        case '"': val.push_back('"'); break;
                        case '\\': val.push_back('\\'); break;
                        default: val.push_back(esc); break;
                    }
                } else if (c == '"') {
                    closed = true;
                    break;
                } else {
                    val.push_back(c);
                }
            }
            if (!closed) {
                throw DiscSourceError(
                    DiscSourceErrorKind::CorruptImage,
                    "Unclosed string in TOC '" + label + "' at line " + std::to_string(line_num));
            }
            tokens.push_back(Token{std::move(val), true});
            continue;
        }
        std::string val;
        while (i < line.size() &&
               !std::isspace(static_cast<unsigned char>(line[i])) &&
               line[i] != '{' && line[i] != '}') {
            val.push_back(line[i++]);
        }
        tokens.push_back(Token{std::move(val), false});
    }
    return tokens;
}

std::optional<std::int64_t> parse_toc_time_or_sectors(std::string_view token) {
    if (token.empty()) {
        return std::nullopt;
    }
    if (token.find(':') != std::string_view::npos) {
        return parse_msf_to_sectors(token);
    }
    std::int64_t val = 0;
    for (const char c : token) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        val = val * 10 + (c - '0');
    }
    return val;
}

std::optional<std::uint64_t> parse_base_offset_token(std::string_view token) {
    if (token.size() < 2U || token[0] != '#') {
        return std::nullopt;
    }
    const std::string_view num = token.substr(1);
    std::uint64_t val = 0;
    for (const char c : num) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        val = val * 10U + static_cast<std::uint64_t>(c - '0');
    }
    return val;
}

std::uint32_t sector_size_for_mode(const std::string& mode_upper, TrackType& out_type) {
    if (mode_upper == "AUDIO") {
        out_type = TrackType::Audio;
        return AudioFormat::kBytesPerSector;
    }
    if (mode_upper == "MODE1" || mode_upper == "MODE2_FORM1") {
        out_type = TrackType::Data;
        return 2048U;
    }
    if (mode_upper == "MODE2") {
        out_type = TrackType::Data;
        return 2336U;
    }
    if (mode_upper == "MODE2_FORM2") {
        out_type = TrackType::Data;
        return 2324U;
    }
    if (mode_upper == "MODE1_RAW" || mode_upper == "MODE2_RAW" ||
        mode_upper == "MODE2_FORM_MIX") {
        out_type = TrackType::Data;
        return 2352U;
    }
    out_type = TrackType::Unknown;
    return 2352U;
}

struct PendingTocSegment {
    bool isSilence{false};
    std::string filename{};
    bool isAudioFileDirective{false};
    std::uint64_t baseOffsetBytes{0};
    std::int64_t startSectors{0};
    std::optional<std::int64_t> lengthSectors{};
};

struct PendingTocTrack {
    int number{1};
    TrackType type{TrackType::Audio};
    std::string modeString{"AUDIO"};
    std::uint32_t sectorSize{2352U};
    bool explicitSwap{false};
    std::optional<std::int64_t> startRelSectors{};
    std::vector<std::int64_t> extraIndexRelSectors{};
    std::vector<PendingTocSegment> segments{};
    TrackMetadata metadata{};
};

void apply_cd_text_field(
    std::string_view key_upper,
    const std::string& value,
    DiscMetadata& disc_meta,
    PendingTocTrack* current_track) {
    if (current_track == nullptr) {
        if (key_upper == "TITLE") disc_meta.title = value;
        else if (key_upper == "PERFORMER") disc_meta.performer = value;
        else if (key_upper == "SONGWRITER") disc_meta.songwriter = value;
        else if (key_upper == "GENRE") disc_meta.genre = value;
    } else {
        if (key_upper == "TITLE") current_track->metadata.title = value;
        else if (key_upper == "PERFORMER") current_track->metadata.performer = value;
        else if (key_upper == "SONGWRITER") current_track->metadata.songwriter = value;
    }
}

} // namespace

ParsedCueSheet parse_toc_stream_with_opener(
    std::istream& input,
    const std::string& source_path_label,
    const LibraryStreamOpener& stream_opener) {
    if (!stream_opener) {
        throw DiscSourceError(
            DiscSourceErrorKind::OpenFailed,
            "parse_toc_stream_with_opener requires a non-null LibraryStreamOpener");
    }

    DiscMetadata disc_metadata{};
    std::vector<PendingTocTrack> pending_tracks;

    int cd_text_brace_depth = 0;
    bool in_language_map = false;
    int active_language_num = -1;
    std::string pending_cd_text_key{};

    std::string raw_line;
    int line_num = 0;
    while (std::getline(input, raw_line)) {
        ++line_num;
        if (line_num == 1 && raw_line.size() >= 3 &&
            static_cast<unsigned char>(raw_line[0]) == 0xEF &&
            static_cast<unsigned char>(raw_line[1]) == 0xBB &&
            static_cast<unsigned char>(raw_line[2]) == 0xBF) {
            raw_line.erase(0, 3);
        }
        if (!raw_line.empty() && raw_line.back() == '\r') {
            raw_line.pop_back();
        }
        const std::string cleaned = trim_ws(strip_line_comment(raw_line));
        if (cleaned.empty()) {
            continue;
        }

        const std::vector<Token> tokens = tokenize_toc_line(cleaned, source_path_label, line_num);
        for (std::size_t ti = 0; ti < tokens.size(); ++ti) {
            const std::string upper = to_upper_ascii(tokens[ti].value);

            // Track nested CD_TEXT { ... } blocks.
            if (cd_text_brace_depth > 0) {
                if (tokens[ti].value == "{") {
                    ++cd_text_brace_depth;
                    continue;
                }
                if (tokens[ti].value == "}") {
                    --cd_text_brace_depth;
                    if (cd_text_brace_depth == 1) {
                        in_language_map = false;
                        active_language_num = -1;
                    }
                    pending_cd_text_key.clear();
                    continue;
                }
                if (upper == "LANGUAGE_MAP") {
                    in_language_map = true;
                    continue;
                }
                if (in_language_map) {
                    continue;
                }
                if (upper == "LANGUAGE" && ti + 1U < tokens.size()) {
                    const auto lang_n = parse_toc_time_or_sectors(tokens[ti + 1U].value);
                    active_language_num = lang_n.has_value() ? static_cast<int>(*lang_n) : -1;
                    ++ti;
                    continue;
                }
                if (!tokens[ti].quoted && (active_language_num == 0 || active_language_num == -1)) {
                    pending_cd_text_key = upper;
                    if (ti + 1U < tokens.size() && tokens[ti + 1U].quoted) {
                        apply_cd_text_field(
                            pending_cd_text_key,
                            tokens[ti + 1U].value,
                            disc_metadata,
                            pending_tracks.empty() ? nullptr : &pending_tracks.back());
                        pending_cd_text_key.clear();
                        ++ti;
                    }
                } else if (tokens[ti].quoted && !pending_cd_text_key.empty()) {
                    apply_cd_text_field(
                        pending_cd_text_key,
                        tokens[ti].value,
                        disc_metadata,
                        pending_tracks.empty() ? nullptr : &pending_tracks.back());
                    pending_cd_text_key.clear();
                }
                continue;
            }

            if (upper == "CD_TEXT") {
                cd_text_brace_depth = 1;
                if (ti + 1U < tokens.size() && tokens[ti + 1U].value == "{") {
                    ++ti;
                }
                continue;
            }

            if (upper == "CD_DA" || upper == "CD_ROM" || upper == "CD_ROM_XA") {
                break;
            }

            if (upper == "CATALOG" && ti + 1U < tokens.size()) {
                disc_metadata.catalog = tokens[ti + 1U].value;
                break;
            }

            if (upper == "TRACK" && ti + 1U < tokens.size()) {
                PendingTocTrack trk{};
                trk.number = static_cast<int>(pending_tracks.size()) + 1;
                trk.modeString = to_upper_ascii(tokens[ti + 1U].value);
                trk.sectorSize = sector_size_for_mode(trk.modeString, trk.type);
                trk.metadata.trackNumber = trk.number;
                pending_tracks.push_back(std::move(trk));
                break;
            }

            if (pending_tracks.empty()) {
                break;
            }
            PendingTocTrack& cur = pending_tracks.back();

            if (upper == "SWAP") {
                cur.explicitSwap = true;
                break;
            }
            if (upper == "ISRC" && ti + 1U < tokens.size()) {
                cur.metadata.isrc = tokens[ti + 1U].value;
                break;
            }
            if (upper == "SILENCE" || upper == "ZERO") {
                if (ti + 1U < tokens.size()) {
                    const auto len = parse_toc_time_or_sectors(tokens[ti + 1U].value);
                    if (!len.has_value() || *len < 0) {
                        throw DiscSourceError(
                            DiscSourceErrorKind::CorruptImage,
                            "Invalid " + upper + " length in TOC '" + source_path_label +
                                "' at line " + std::to_string(line_num));
                    }
                    cur.segments.push_back(PendingTocSegment{
                        .isSilence = true,
                        .lengthSectors = *len,
                    });
                }
                break;
            }
            if (upper == "START") {
                if (ti + 1U < tokens.size()) {
                    const auto off = parse_toc_time_or_sectors(tokens[ti + 1U].value);
                    if (!off.has_value() || *off < 0) {
                        throw DiscSourceError(
                            DiscSourceErrorKind::CorruptImage,
                            "Invalid START offset in TOC '" + source_path_label +
                                "' at line " + std::to_string(line_num));
                    }
                    cur.startRelSectors = *off;
                } else {
                    std::int64_t accum = 0;
                    for (const auto& seg : cur.segments) {
                        accum += seg.lengthSectors.value_or(0);
                    }
                    cur.startRelSectors = accum;
                }
                break;
            }
            if (upper == "INDEX" && ti + 1U < tokens.size()) {
                const auto off = parse_toc_time_or_sectors(tokens[ti + 1U].value);
                if (!off.has_value() || *off < 0) {
                    throw DiscSourceError(
                        DiscSourceErrorKind::CorruptImage,
                        "Invalid INDEX offset in TOC '" + source_path_label +
                            "' at line " + std::to_string(line_num));
                }
                cur.extraIndexRelSectors.push_back(*off);
                break;
            }
            if (upper == "FILE" || upper == "DATAFILE" || upper == "AUDIOFILE") {
                if (ti + 1U >= tokens.size()) {
                    throw DiscSourceError(
                        DiscSourceErrorKind::CorruptImage,
                        upper + " missing filename in TOC '" + source_path_label +
                            "' at line " + std::to_string(line_num));
                }
                PendingTocSegment seg{};
                seg.isSilence = false;
                seg.isAudioFileDirective = (upper == "AUDIOFILE");
                seg.filename = tokens[ti + 1U].value;

                std::size_t arg_idx = ti + 2U;
                if (arg_idx < tokens.size()) {
                    if (const auto base_off = parse_base_offset_token(tokens[arg_idx].value)) {
                        seg.baseOffsetBytes = *base_off;
                        ++arg_idx;
                    }
                }

                if (upper == "DATAFILE") {
                    if (arg_idx < tokens.size()) {
                        seg.lengthSectors = parse_toc_time_or_sectors(tokens[arg_idx].value);
                    }
                } else {
                    if (arg_idx < tokens.size()) {
                        const auto st = parse_toc_time_or_sectors(tokens[arg_idx].value);
                        if (!st.has_value() || *st < 0) {
                            throw DiscSourceError(
                                DiscSourceErrorKind::CorruptImage,
                                "Invalid start offset for " + upper + " in TOC '" + source_path_label +
                                    "' at line " + std::to_string(line_num));
                        }
                        seg.startSectors = *st;
                        ++arg_idx;
                    }
                    if (arg_idx < tokens.size()) {
                        const auto len = parse_toc_time_or_sectors(tokens[arg_idx].value);
                        if (!len.has_value() || *len < 0) {
                            throw DiscSourceError(
                                DiscSourceErrorKind::CorruptImage,
                                "Invalid length for " + upper + " in TOC '" + source_path_label +
                                    "' at line " + std::to_string(line_num));
                        }
                        seg.lengthSectors = *len;
                    }
                }
                cur.segments.push_back(std::move(seg));
                break;
            }
            break;
        }
    }

    if (pending_tracks.empty()) {
        throw DiscSourceError(
            DiscSourceErrorKind::UnsupportedLayout,
            "TOC image contains no tracks: '" + source_path_label + "'");
    }

    // Open each distinct referenced stream once, wrapping compressed formats via libsndfile.
    std::map<std::string, std::shared_ptr<library::ILibraryRandomAccessStream>> stream_cache;
    std::map<std::string, bool> stream_is_decoded_pcm;
    auto open_backing = [&](const std::string& filename)
        -> std::pair<std::shared_ptr<library::ILibraryRandomAccessStream>, bool> {
        if (const auto it = stream_cache.find(filename); it != stream_cache.end()) {
            return {it->second, stream_is_decoded_pcm[filename]};
        }
        auto raw = stream_opener(filename);
        if (!raw) {
            throw DiscSourceError(
                DiscSourceErrorKind::CorruptImage,
                "Referenced TOC data file not found: '" + filename + "'");
        }
        const bool is_encoded = is_sndfile_extension(filename);
        std::shared_ptr<library::ILibraryRandomAccessStream> final_stream =
            is_encoded ? open_sndfile_pcm_stream(std::move(raw)) : std::move(raw);
        stream_cache.emplace(filename, final_stream);
        stream_is_decoded_pcm.emplace(filename, is_encoded);
        return {final_stream, is_encoded};
    };

    ParsedCueSheet result{};
    result.layout.sourceKind = "TOC Image (virtual stream)";
    result.layout.sourcePath = source_path_label;
    result.layout.discMetadata = std::move(disc_metadata);

    std::int64_t current_lba = 0;
    for (const auto& pt : pending_tracks) {
        if (pt.segments.empty()) {
            throw DiscSourceError(
                DiscSourceErrorKind::CorruptImage,
                "TOC track " + std::to_string(pt.number) + " has no data or silence segments");
        }

        const std::int64_t track_start_lba = current_lba;
        std::int64_t syn_pregap_sectors = 0;
        std::int64_t syn_postgap_sectors = 0;
        bool saw_file = false;
        std::shared_ptr<library::ILibraryRandomAccessStream> file_stream{};
        std::string file_logical_name{};
        std::uint64_t file_byte_offset = 0;
        std::int64_t file_backed_sectors = 0;
        bool swap_audio_bytes = false;

        for (const auto& seg : pt.segments) {
            if (seg.isSilence) {
                const std::int64_t len = seg.lengthSectors.value_or(0);
                if (!saw_file) {
                    syn_pregap_sectors += len;
                } else {
                    syn_postgap_sectors += len;
                }
                continue;
            }

            if (saw_file) {
                throw DiscSourceError(
                    DiscSourceErrorKind::UnsupportedLayout,
                    "Multiple backing file segments in TOC track " + std::to_string(pt.number) +
                        " are not yet supported in virtual stream mode");
            }
            saw_file = true;

            auto [stream, is_decoded_pcm] = open_backing(seg.filename);
            const std::uint64_t stream_bytes = stream->size();
            const std::uint64_t byte_offset =
                seg.baseOffsetBytes +
                static_cast<std::uint64_t>(seg.startSectors) * pt.sectorSize;

            if (byte_offset > stream_bytes) {
                throw DiscSourceError(
                    DiscSourceErrorKind::CorruptImage,
                    "TOC track " + std::to_string(pt.number) + " offset exceeds stream size for '" +
                        seg.filename + "'");
            }

            std::int64_t len_sectors = 0;
            if (seg.lengthSectors.has_value()) {
                len_sectors = *seg.lengthSectors;
            } else {
                const std::uint64_t rem = stream_bytes - byte_offset;
                len_sectors = static_cast<std::int64_t>(rem / pt.sectorSize);
            }

            if (len_sectors <= 0) {
                throw DiscSourceError(
                    DiscSourceErrorKind::CorruptImage,
                    "TOC track " + std::to_string(pt.number) + " has empty audio segment in '" +
                        seg.filename + "'");
            }

            const std::uint64_t required_end =
                byte_offset + static_cast<std::uint64_t>(len_sectors) * pt.sectorSize;
            if (required_end > stream_bytes) {
                throw DiscSourceError(
                    DiscSourceErrorKind::CorruptImage,
                    "Truncated audio stream for TOC track " + std::to_string(pt.number) +
                        " (file '" + seg.filename + "': need " + std::to_string(required_end) +
                        " bytes, have " + std::to_string(stream_bytes) + ")");
            }

            file_stream = std::move(stream);
            file_logical_name = seg.filename;
            file_byte_offset = byte_offset;
            file_backed_sectors = len_sectors;

            if (pt.type == TrackType::Audio && !is_decoded_pcm) {
                // In cdrdao .toc descriptors, raw .bin audio files are big-endian (S16BE)
                // by default; explicit SWAP toggles byte order relative to cdrdao convention.
                const bool default_be =
                    !seg.isAudioFileDirective && has_extension(seg.filename, ".bin");
                swap_audio_bytes = pt.explicitSwap ? !default_be : default_be;
            }
        }

        const std::int64_t total_len = syn_pregap_sectors + file_backed_sectors + syn_postgap_sectors;
        if (total_len <= 0) {
            throw DiscSourceError(
                DiscSourceErrorKind::CorruptImage,
                "TOC track " + std::to_string(pt.number) + " has zero length");
        }
        const std::int64_t track_end_lba = track_start_lba + total_len;
        const std::int64_t index01_lba =
            track_start_lba + pt.startRelSectors.value_or(syn_pregap_sectors);

        if (index01_lba < track_start_lba || index01_lba >= track_end_lba) {
            throw DiscSourceError(
                DiscSourceErrorKind::CorruptImage,
                "Invalid START offset for TOC track " + std::to_string(pt.number));
        }

        TrackInfo tinfo{};
        tinfo.number = pt.number;
        tinfo.type = pt.type;
        tinfo.startLba = track_start_lba;
        tinfo.endLba = track_end_lba;
        tinfo.index01Lba = index01_lba;

        const std::int64_t pregap_len = index01_lba - track_start_lba;
        tinfo.pregapLength = pregap_len;
        if (pregap_len > 0) {
            tinfo.pregapStartLba = track_start_lba;
            tinfo.pregapInFile = (syn_pregap_sectors == 0);
            tinfo.indexes.push_back(IndexInfo{
                .trackNumber = pt.number,
                .number = 0,
                .lba = track_start_lba,
                .explicitFromSource = true,
            });
        }
        tinfo.indexes.push_back(IndexInfo{
            .trackNumber = pt.number,
            .number = 1,
            .lba = index01_lba,
            .explicitFromSource = true,
        });
        int next_idx_num = 2;
        for (const std::int64_t rel : pt.extraIndexRelSectors) {
            const std::int64_t idx_lba = track_start_lba + rel;
            if (idx_lba < tinfo.indexes.back().lba || idx_lba >= track_end_lba) {
                throw DiscSourceError(
                    DiscSourceErrorKind::CorruptImage,
                    "Invalid sub-index offset on TOC track " + std::to_string(pt.number));
            }
            tinfo.indexes.push_back(IndexInfo{
                .trackNumber = pt.number,
                .number = next_idx_num++,
                .lba = idx_lba,
                .explicitFromSource = true,
            });
        }
        tinfo.postgapLength = syn_postgap_sectors;

        CueTrackStorage storage{};
        storage.trackNumber = pt.number;
        storage.trackType = pt.type;
        storage.modeString = pt.modeString;
        storage.filePath = saw_file ? std::filesystem::path(file_logical_name) : std::filesystem::path{};
        storage.stream = std::move(file_stream);
        storage.fileType = swap_audio_bytes ? CueFileType::Motorola : CueFileType::Binary;
        storage.swapAudioBytes = swap_audio_bytes;
        storage.sectorByteSize = pt.sectorSize;
        storage.syntheticPregapStartLba = track_start_lba;
        storage.syntheticPregapLength = syn_pregap_sectors;
        storage.fileBackedStartLba = track_start_lba + syn_pregap_sectors;
        storage.fileBackedLength = file_backed_sectors;
        storage.fileByteOffset = file_byte_offset;
        storage.syntheticPostgapStartLba = track_start_lba + syn_pregap_sectors + file_backed_sectors;
        storage.syntheticPostgapLength = syn_postgap_sectors;

        result.layout.tracks.push_back(std::move(tinfo));
        result.layout.trackMetadata.push_back(pt.metadata);
        result.trackStorages.push_back(std::move(storage));

        current_lba = track_end_lba;
    }

    result.layout.discInfo.firstTrack = result.layout.tracks.front().number;
    result.layout.discInfo.lastTrack = result.layout.tracks.back().number;
    result.layout.discInfo.startLba = result.layout.tracks.front().startLba;
    result.layout.discInfo.endLba = result.layout.tracks.back().endLba;
    result.layout.discInfo.sessions = 1;
    result.layout.discInfo.rawStartSector = result.layout.discInfo.startLba;
    result.layout.discInfo.rawEndSector = result.layout.discInfo.endLba;
    return result;
}

ParsedCueSheet parse_toc_from_stream_opener(
    std::string_view toc_logical_name,
    const LibraryStreamOpener& stream_opener) {
    if (!stream_opener) {
        throw DiscSourceError(
            DiscSourceErrorKind::OpenFailed,
            "LibraryStreamOpener is null");
    }
    auto toc_stream = stream_opener(toc_logical_name);
    if (!toc_stream) {
        throw DiscSourceError(
            DiscSourceErrorKind::CorruptImage,
            "Cannot open virtual TOC descriptor: '" + std::string(toc_logical_name) + "'");
    }
    const std::uint64_t total_size = toc_stream->size();
    std::string content(static_cast<std::size_t>(total_size), '\0');
    std::uint64_t offset = 0;
    while (offset < total_size) {
        const std::size_t n = toc_stream->readAt(
            offset,
            std::span<std::byte>(
                reinterpret_cast<std::byte*>(content.data()) + static_cast<std::size_t>(offset),
                static_cast<std::size_t>(total_size - offset)));
        if (n == 0) {
            content.resize(static_cast<std::size_t>(offset));
            break;
        }
        offset += static_cast<std::uint64_t>(n);
    }
    std::istringstream iss(content);
    return parse_toc_stream_with_opener(iss, std::string(toc_logical_name), stream_opener);
}

} // namespace mycds
