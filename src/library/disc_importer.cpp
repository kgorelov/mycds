#include "library/disc_importer.hpp"

#include "library/disc_identity.hpp"
#include "library/library_error.hpp"
#include "library/library_json.hpp"
#include "metadata/cddb_disc_id.hpp"
#include "source/cue_parser.hpp"
#include "source/image_source.hpp"
#include "source/local_file_stream.hpp"
#include "source/sndfile_stream.hpp"
#include "source/toc_parser.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace mycds::library {

namespace {

namespace fs = std::filesystem;

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const unsigned char c : sv) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

std::string to_upper_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const unsigned char c : sv) {
        out.push_back(static_cast<char>(std::toupper(c)));
    }
    return out;
}

std::vector<std::string> extract_quoted_filenames_from_stream(
    std::istream& in,
    DescriptorFormat format) {
    std::vector<std::string> names;
    std::set<std::string> seen;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        // Strip leading UTF-8 BOM if present.
        if (line.size() >= 3 &&
            static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB &&
            static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }
        std::size_t pos = 0;
        while (pos < line.size() && std::isspace(static_cast<unsigned char>(line[pos]))) ++pos;
        std::size_t kw_end = pos;
        while (kw_end < line.size() && !std::isspace(static_cast<unsigned char>(line[kw_end]))) ++kw_end;
        const std::string kw = to_upper_ascii(std::string_view(line).substr(pos, kw_end - pos));

        const bool is_file_kw = (format == DescriptorFormat::Cue)
            ? (kw == "FILE")
            : (kw == "FILE" || kw == "DATAFILE" || kw == "AUDIOFILE");
        if (!is_file_kw) {
            continue;
        }

        std::size_t arg = kw_end;
        while (arg < line.size() && std::isspace(static_cast<unsigned char>(line[arg]))) ++arg;
        std::string filename;
        if (arg < line.size() && line[arg] == '"') {
            const std::size_t end_q = line.find('"', arg + 1U);
            if (end_q != std::string::npos) {
                filename = line.substr(arg + 1U, end_q - arg - 1U);
            }
        } else {
            const std::size_t end_tok = line.find_first_of(" \t", arg);
            filename = line.substr(arg, end_tok - arg);
        }

        std::replace(filename.begin(), filename.end(), '\\', '/');
        if (!filename.empty() && seen.insert(filename).second) {
            names.push_back(std::move(filename));
        }
    }
    return names;
}

std::vector<std::string> extract_quoted_filenames_from_descriptor(
    const fs::path& descriptor_path,
    DescriptorFormat format) {
    std::ifstream in(descriptor_path, std::ios::binary);
    if (!in.is_open()) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Failed to open descriptor file: '" + descriptor_path.string() + "'");
    }
    return extract_quoted_filenames_from_stream(in, format);
}

fs::path resolve_companion_file(const fs::path& base_dir, const std::string& raw_name) {
    std::error_code ec;
    const fs::path direct = base_dir / raw_name;
    if (fs::exists(direct, ec) && fs::is_regular_file(direct, ec)) {
        return direct;
    }
    const std::string target_base = fs::path(raw_name).filename().string();
    const fs::path same_dir = base_dir / target_base;
    if (fs::exists(same_dir, ec) && fs::is_regular_file(same_dir, ec)) {
        return same_dir;
    }
    // Case-insensitive fallback within descriptor directory.
    const std::string target_lower = to_lower_ascii(target_base);
    if (fs::is_directory(base_dir, ec)) {
        for (const auto& entry : fs::directory_iterator(base_dir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            if (to_lower_ascii(entry.path().filename().string()) == target_lower) {
                return entry.path();
            }
        }
    }
    throw LibraryError(
        LibraryErrorKind::NotFound,
        "Referenced companion data file not found: '" + raw_name + "' near '" + base_dir.string() + "'");
}

std::string canonical_data_extension(const fs::path& path) {
    const std::string ext = to_lower_ascii(path.extension().string());
    if (ext == ".flac") return ".flac";
    if (ext == ".wav" || ext == ".wave") return ".wav";
    if (ext == ".aif" || ext == ".aiff") return ".aiff";
    if (ext == ".ogg") return ".ogg";
    if (ext == ".wv") return ".wv";
    // Any other accepted backing file (.bin, .img, .raw, extensionless) is raw 2352-byte PCM.
    return ".bin";
}

AudioEncoding detect_audio_encoding(
    DescriptorFormat desc_fmt,
    const std::vector<std::string>& data_filenames,
    bool has_big_endian_pcm) {
    for (const auto& name : data_filenames) {
        const std::string ext = to_lower_ascii(fs::path(name).extension().string());
        if (ext == ".flac") return AudioEncoding::Flac;
        if (ext == ".wav" || ext == ".wave") return AudioEncoding::Wav;
    }
    if (has_big_endian_pcm || desc_fmt == DescriptorFormat::Toc) {
        return AudioEncoding::RawPcmBe;
    }
    return AudioEncoding::RawPcmLe;
}

class MemoryRandomAccessStream final : public ILibraryRandomAccessStream {
public:
    MemoryRandomAccessStream(std::string logical_name, std::string data)
        : logical_name_(std::move(logical_name)), data_(std::move(data)) {}

    [[nodiscard]] std::string logicalName() const override { return logical_name_; }
    [[nodiscard]] std::uint64_t size() const noexcept override { return data_.size(); }

    std::size_t readAt(std::uint64_t byteOffset, std::span<std::byte> destination) override {
        if (byteOffset >= data_.size() || destination.empty()) {
            return 0U;
        }
        const std::size_t avail = static_cast<std::size_t>(data_.size() - byteOffset);
        const std::size_t n = std::min(avail, destination.size());
        std::memcpy(destination.data(), data_.data() + byteOffset, n);
        return n;
    }

private:
    std::string logical_name_{};
    std::string data_{};
};

class ProgressRandomAccessStream final : public ILibraryRandomAccessStream {
public:
    ProgressRandomAccessStream(
        ILibraryRandomAccessStream& inner,
        std::uint64_t base_offset,
        std::uint64_t grand_total,
        const std::function<void(std::uint64_t, std::uint64_t)>& on_progress,
        std::atomic<bool>* cancel_flag)
        : inner_(inner),
          base_offset_(base_offset),
          grand_total_(grand_total),
          on_progress_(on_progress),
          cancel_flag_(cancel_flag) {}

    [[nodiscard]] std::string logicalName() const override { return inner_.logicalName(); }
    [[nodiscard]] std::uint64_t size() const noexcept override { return inner_.size(); }

    std::size_t readAt(std::uint64_t byteOffset, std::span<std::byte> destination) override {
        if (cancel_flag_ != nullptr && cancel_flag_->load(std::memory_order_relaxed)) {
            throw LibraryError(LibraryErrorKind::Cancelled, "Import cancelled");
        }
        const std::size_t n = inner_.readAt(byteOffset, destination);
        if (n > 0U && on_progress_) {
            const std::uint64_t end_pos = base_offset_ + byteOffset + static_cast<std::uint64_t>(n);
            if (end_pos > reported_max_) {
                reported_max_ = end_pos;
                on_progress_(std::min(reported_max_, grand_total_), grand_total_);
            }
        }
        return n;
    }

private:
    ILibraryRandomAccessStream& inner_;
    std::uint64_t base_offset_{0};
    std::uint64_t grand_total_{0};
    std::uint64_t reported_max_{0};
    const std::function<void(std::uint64_t, std::uint64_t)>& on_progress_;
    std::atomic<bool>* cancel_flag_{nullptr};
};

/// Rewrites descriptor file references (`FILE` in `.cue`, `FILE`/`DATAFILE`/`AUDIOFILE`
/// in `.toc`) to normalized library filenames (`disc.<ext>` or `track01.<ext>`, ...) and,
/// for big-endian raw PCM files referenced via `.cue`, rewrites `BINARY` -> `MOTOROLA` so
/// the imported descriptor is completely self-describing without a sibling `.toc`.
std::pair<bool, std::string> rewrite_descriptor_text_references(
    const std::string& content,
    DescriptorFormat format,
    const std::map<std::string, std::string>& rename_map,
    const std::set<std::string>& big_endian_basenames) {
    std::string out;
    out.reserve(content.size() + 64U);
    bool modified = false;

    std::size_t pos = 0;
    bool first_line = true;
    while (pos < content.size()) {
        const std::size_t nl = content.find('\n', pos);
        const std::size_t line_end = (nl == std::string::npos) ? content.size() : (nl + 1U);
        std::string line = content.substr(pos, line_end - pos);
        pos = line_end;

        // Preserve exact line ending (\r\n or \n).
        std::string ending;
        if (!line.empty() && line.back() == '\n') {
            ending = "\n";
            line.pop_back();
        }
        if (!line.empty() && line.back() == '\r') {
            ending.insert(ending.begin(), '\r');
            line.pop_back();
        }

        // Preserve optional leading UTF-8 BOM on line 1 while parsing keyword after it.
        std::size_t bom_len = 0;
        if (first_line && line.size() >= 3U &&
            static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB &&
            static_cast<unsigned char>(line[2]) == 0xBF) {
            bom_len = 3U;
        }
        first_line = false;

        std::size_t lead = bom_len;
        while (lead < line.size() && (line[lead] == ' ' || line[lead] == '\t')) ++lead;
        std::size_t kw_end = lead;
        while (kw_end < line.size() && line[kw_end] != ' ' && line[kw_end] != '\t') ++kw_end;
        const std::string kw = to_upper_ascii(std::string_view(line).substr(lead, kw_end - lead));
        const bool is_file_kw = (format == DescriptorFormat::Cue)
            ? (kw == "FILE")
            : (kw == "FILE" || kw == "DATAFILE" || kw == "AUDIOFILE");

        if (is_file_kw) {
            std::size_t arg = kw_end;
            while (arg < line.size() && (line[arg] == ' ' || line[arg] == '\t')) ++arg;

            std::string filename;
            std::size_t tok_start = arg;
            std::size_t tok_end = std::string::npos;
            if (arg < line.size() && line[arg] == '"') {
                const std::size_t end_q = line.find('"', arg + 1U);
                if (end_q != std::string::npos) {
                    filename = line.substr(arg + 1U, end_q - arg - 1U);
                    tok_end = end_q + 1U;
                }
            } else if (arg < line.size()) {
                const std::size_t end_tok = line.find_first_of(" \t", arg);
                tok_end = (end_tok == std::string::npos) ? line.size() : end_tok;
                filename = line.substr(arg, tok_end - arg);
            }

            if (!filename.empty() && tok_end != std::string::npos) {
                std::string norm_rel = filename;
                std::replace(norm_rel.begin(), norm_rel.end(), '\\', '/');
                const std::string rel_lower = to_lower_ascii(norm_rel);
                const std::string base_lower = to_lower_ascii(fs::path(norm_rel).filename().string());

                // For CUE files, check BINARY -> MOTOROLA first (indices shift after replacing filename).
                if (format == DescriptorFormat::Cue && big_endian_basenames.count(base_lower) > 0U) {
                    std::size_t type_start = tok_end;
                    while (type_start < line.size() && (line[type_start] == ' ' || line[type_start] == '\t')) {
                        ++type_start;
                    }
                    std::size_t type_end = type_start;
                    while (type_end < line.size() && line[type_end] != ' ' && line[type_end] != '\t') {
                        ++type_end;
                    }
                    if (to_upper_ascii(line.substr(type_start, type_end - type_start)) == "BINARY") {
                        line.replace(type_start, type_end - type_start, "MOTOROLA");
                        modified = true;
                    }
                }

                auto it = rename_map.find(rel_lower);
                if (it == rename_map.end()) {
                    it = rename_map.find(base_lower);
                }
                if (it != rename_map.end()) {
                    const std::string replacement = "\"" + it->second + "\"";
                    if (line.substr(tok_start, tok_end - tok_start) != replacement) {
                        line.replace(tok_start, tok_end - tok_start, replacement);
                        modified = true;
                    }
                }
            }
        }

        out += line;
        out += ending;
    }

    return {modified, std::move(out)};
}

std::pair<bool, std::string> rewrite_descriptor_references(
    const fs::path& desc_path,
    DescriptorFormat format,
    const std::map<std::string, std::string>& rename_map,
    const std::set<std::string>& big_endian_basenames) {
    std::ifstream in(desc_path, std::ios::binary);
    if (!in) {
        return {false, {}};
    }
    std::ostringstream raw;
    raw << in.rdbuf();
    return rewrite_descriptor_text_references(raw.str(), format, rename_map, big_endian_basenames);
}

} // namespace

DiscImporter::DiscImporter(std::shared_ptr<DiscEnrichmentPipeline> enrichment_pipeline)
    : enrichment_pipeline_(enrichment_pipeline
                               ? std::move(enrichment_pipeline)
                               : std::make_shared<DiscEnrichmentPipeline>()) {}

ImportResult DiscImporter::importImage(
    ILibrary& library,
    const ImportOptions& options) const {
    auto report = [&](std::string_view msg) {
        if (options.onProgress) {
            options.onProgress(msg);
        }
    };

    const fs::path& desc_path = options.descriptorPath;
    std::error_code ec;
    const bool is_audio_dir =
        !desc_path.empty() && fs::exists(desc_path, ec) && fs::is_directory(desc_path, ec);
    if (desc_path.empty() || !fs::exists(desc_path, ec) ||
        (!is_audio_dir && !fs::is_regular_file(desc_path, ec))) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Descriptor file or audio directory not found: '" + desc_path.string() + "'");
    }

    const std::string ext = is_audio_dir ? std::string(".cue") : to_lower_ascii(desc_path.extension().string());
    DescriptorFormat desc_fmt = DescriptorFormat::Cue;
    if (is_audio_dir || ext == ".cue") {
        desc_fmt = DescriptorFormat::Cue;
    } else if (ext == ".toc") {
        desc_fmt = DescriptorFormat::Toc;
    } else {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "Unsupported disc descriptor format '" + ext + "' (expected .cue, .toc, or audio directory)");
    }

    std::string synthetic_cue_text;
    if (is_audio_dir) {
        try {
            synthetic_cue_text = mycds::build_cue_text_from_directory(desc_path);
        } catch (const std::exception& ex) {
            throw LibraryError(LibraryErrorKind::CorruptData, ex.what());
        }
    }

    auto check_cancelled = [&]() {
        if (options.cancelFlag != nullptr && options.cancelFlag->load(std::memory_order_relaxed)) {
            throw LibraryError(LibraryErrorKind::Cancelled, "Import cancelled");
        }
    };

    check_cancelled();
    report("Parsing disc descriptor...");
    std::unique_ptr<mycds::DiscSource> source;
    try {
        source = open_image_source(desc_path.string());
    } catch (const std::exception& ex) {
        throw LibraryError(LibraryErrorKind::CorruptData, ex.what());
    }

    const mycds::DiscInfo disc_info = source->getDiscInfo();
    const std::vector<mycds::TrackInfo> tracks = source->getTracks();
    const mycds::DiscMetadata embedded_disc_meta = source->getDiscMetadata();
    const std::vector<mycds::TrackMetadata> embedded_track_meta = source->getTrackMetadata();

    const std::string toc_sig = compute_toc_signature(disc_info, tracks);
    const std::string candidate_uid = compute_disc_uid(toc_sig, options.edition);

    // 1. Early duplicate check BEFORE any online lookups or audio file copying.
    const auto existing = library.findDiscsByToc(toc_sig);
    if (!existing.empty()) {
        if (!options.allowDuplicateToc) {
            throw LibraryError(
                LibraryErrorKind::AlreadyExists,
                "Disc already exists in library: " + existing.front().discUid,
                existing.front().discUid);
        }
        const std::string norm_ed = normalize_edition(options.edition);
        if (norm_ed.empty()) {
            throw LibraryError(
                LibraryErrorKind::InvalidArgument,
                "allowDuplicateToc requires a non-empty edition label");
        }
        for (const auto& s : existing) {
            if (normalize_edition(s.edition) == norm_ed || s.discUid == candidate_uid) {
                throw LibraryError(
                    LibraryErrorKind::AlreadyExists,
                    "Disc edition '" + options.edition + "' already exists in library: " + s.discUid,
                    s.discUid);
            }
        }
    }

    // 2. Discover local companion sidecars and artwork scans.
    report("Scanning local sidecars and artwork...");
    std::string cddb_disc_id;
    try {
        cddb_disc_id = mycds::calculate_cddb_disc_id(disc_info, tracks).discIdHex;
    } catch (...) {
    }
    const LocalCompanionAssets local_assets = scan_local_companion_assets(desc_path, cddb_disc_id);

    // 3. Run metadata / artwork / editorial enrichment (reusing pre-enriched or cached data).
    check_cancelled();
    EnrichmentResult enriched{};
    if (options.enrich) {
        const fs::path cache_root = options.enrichmentCacheRoot.empty()
            ? default_enrichment_cache_root()
            : options.enrichmentCacheRoot;
        if (options.preEnriched) {
            enriched = *options.preEnriched;
        } else if (auto cached = load_enrichment_cache(toc_sig, cache_root)) {
            report("Using cached metadata and artwork...");
            enriched = std::move(*cached);
        } else {
            report("Enriching metadata and artwork...");
            if (options.fetchingEnrichmentFlag != nullptr) {
                options.fetchingEnrichmentFlag->store(true, std::memory_order_relaxed);
            }
            struct FlagResetGuard {
                std::atomic<bool>* flag;
                ~FlagResetGuard() {
                    if (flag != nullptr) {
                        flag->store(false, std::memory_order_relaxed);
                    }
                }
            } reset_guard{options.fetchingEnrichmentFlag};

            enriched = enrichment_pipeline_->enrich(
                disc_info,
                tracks,
                embedded_disc_meta,
                embedded_track_meta,
                local_assets,
                options.enrichmentOptions);
            save_enrichment_cache(toc_sig, enriched, cache_root);
        }

        // Merge local scans/artwork without downgrading a higher-resolution remote image.
        for (const auto& local_art : local_assets.artworks) {
            auto it = std::find_if(
                enriched.artworks.begin(), enriched.artworks.end(),
                [&](const DiscoveredArtwork& a) {
                    return a.role == local_art.role && a.index == local_art.index;
                });
            if (it == enriched.artworks.end()) {
                enriched.artworks.push_back(local_art);
            } else if (is_higher_quality_image(local_art.data, it->data)) {
                *it = local_art;
            }
        }
    } else {
        // Still apply local sidecar & embedded descriptor tags + local scans when --no-enrich is used.
        EnrichmentOptions offline_opts{};
        offline_opts.enableCddb = false;
        offline_opts.enableMusicBrainz = false;
        offline_opts.enableCoverArtArchive = false;
        offline_opts.enableWikipedia = false;
        enriched = enrichment_pipeline_->enrich(
            disc_info,
            tracks,
            embedded_disc_meta,
            embedded_track_meta,
            local_assets,
            offline_opts);
    }

    if (enriched.discMetadata.databaseDiscId.empty() && !cddb_disc_id.empty()) {
        enriched.discMetadata.databaseDiscId = cddb_disc_id;
    }

    // 4. Resolve companion data files on disk (and detect big-endian raw PCM for .cue).
    const fs::path base_dir = is_audio_dir
        ? desc_path
        : (desc_path.has_parent_path() ? desc_path.parent_path() : fs::current_path());
    std::set<std::string> big_endian_basenames;
    std::vector<std::string> raw_data_names;
    if (is_audio_dir) {
        std::istringstream iss(synthetic_cue_text);
        raw_data_names = extract_quoted_filenames_from_stream(iss, DescriptorFormat::Cue);
    } else {
        if (desc_fmt == DescriptorFormat::Cue) {
            const mycds::ParsedCueSheet parsed_cue = mycds::parse_cue_file(desc_path);
            for (const auto& storage : parsed_cue.trackStorages) {
                if (!storage.swapAudioBytes) continue;
                const std::string f_ext = to_lower_ascii(storage.filePath.extension().string());
                if (f_ext == ".flac" || f_ext == ".wav" || f_ext == ".wave") continue;
                big_endian_basenames.insert(to_lower_ascii(storage.filePath.filename().string()));
            }
        }
        raw_data_names = extract_quoted_filenames_from_descriptor(desc_path, desc_fmt);
    }
    const bool has_big_endian_pcm = !big_endian_basenames.empty();
    if (raw_data_names.empty()) {
        throw LibraryError(
            LibraryErrorKind::CorruptData,
            "No backing audio/data files referenced in '" + desc_path.string() + "'");
    }

    // Deduplicate physical files and assign clean canonical library filenames:
    //   1 file  -> disc.<ext>
    //   N files -> track01.<ext>, track02.<ext>, ...
    struct UniqueDataFile {
        fs::path path{};
        std::string canonical_key{};
        std::string target_name{};
        std::vector<std::string> ref_keys{};
    };
    std::vector<UniqueDataFile> unique_files;
    std::map<std::string, std::size_t> canonical_to_idx;
    for (const auto& raw_name : raw_data_names) {
        const fs::path resolved = resolve_companion_file(base_dir, raw_name);
        std::error_code canon_ec;
        fs::path canon = fs::weakly_canonical(resolved, canon_ec);
        const std::string key = canon_ec ? resolved.lexically_normal().string() : canon.string();

        auto it = canonical_to_idx.find(key);
        std::size_t idx = 0;
        if (it == canonical_to_idx.end()) {
            idx = unique_files.size();
            canonical_to_idx.emplace(key, idx);
            unique_files.push_back(UniqueDataFile{.path = resolved, .canonical_key = key});
        } else {
            idx = it->second;
        }
        std::string norm_rel = raw_name;
        std::replace(norm_rel.begin(), norm_rel.end(), '\\', '/');
        unique_files[idx].ref_keys.push_back(to_lower_ascii(norm_rel));
        unique_files[idx].ref_keys.push_back(to_lower_ascii(resolved.filename().string()));
    }

    std::vector<std::pair<std::string, fs::path>> resolved_data_files;
    resolved_data_files.reserve(unique_files.size());
    std::map<std::string, std::string> rename_map;
    const std::size_t pad_width = (unique_files.size() >= 100U) ? 3U : 2U;
    for (std::size_t i = 0; i < unique_files.size(); ++i) {
        const std::string canonical_ext = canonical_data_extension(unique_files[i].path);
        std::string target_name;
        if (unique_files.size() == 1U) {
            target_name = "disc" + canonical_ext;
        } else {
            std::string num = std::to_string(i + 1U);
            if (num.size() < pad_width) {
                num.insert(0U, pad_width - num.size(), '0');
            }
            target_name = "track" + num + canonical_ext;
        }
        unique_files[i].target_name = target_name;
        for (const auto& rk : unique_files[i].ref_keys) {
            rename_map[rk] = target_name;
        }
        resolved_data_files.emplace_back(target_name, unique_files[i].path);
    }

    const std::string desc_logical_name =
        (desc_fmt == DescriptorFormat::Cue) ? "disc.cue" : "disc.toc";
    const auto [desc_rewritten_flag, rewritten_desc_bytes] = is_audio_dir
        ? std::pair<bool, std::string>{true,
              rewrite_descriptor_text_references(synthetic_cue_text, desc_fmt, rename_map, big_endian_basenames).second}
        : rewrite_descriptor_references(desc_path, desc_fmt, rename_map, big_endian_basenames);
    const bool desc_rewritten = is_audio_dir || desc_rewritten_flag;

    // 5. Execute transactional staging & atomic commit.
    check_cancelled();
    report("Staging disc files...");

    // Precompute total byte size so onBytesProgress reports a smooth [0..1] fraction.
    std::uint64_t grand_total_bytes = desc_rewritten
        ? static_cast<std::uint64_t>(rewritten_desc_bytes.size())
        : static_cast<std::uint64_t>(fs::file_size(desc_path, ec));
    for (const auto& [logical_name, file_path] : resolved_data_files) {
        (void)logical_name;
        std::error_code sz_ec;
        const auto sz = fs::file_size(file_path, sz_ec);
        if (!sz_ec) {
            grand_total_bytes += static_cast<std::uint64_t>(sz);
        }
    }
    if (options.onBytesProgress) {
        options.onBytesProgress(0U, grand_total_bytes);
    }

    const TransactionId tx = library.beginTransaction();
    try {
        DiscCreateParams create_params{};
        create_params.kind = DiscKind::Cdda;
        create_params.discInfo = disc_info;
        create_params.tracks = tracks;
        create_params.allowDuplicateToc = options.allowDuplicateToc;
        create_params.metadata.discMetadata = enriched.discMetadata;
        create_params.metadata.trackMetadata = enriched.trackMetadata;
        create_params.metadata.edition = options.edition;
        create_params.metadata.editorialArticles = enriched.editorialArticles;

        const std::string disc_uid = library.createDisc(tx, create_params);

        std::uint64_t total_bytes = 0;
        std::size_t copied_files = 0;

        // Write canonical descriptor file (`disc.cue` or `disc.toc`) with rewritten
        // filenames (and `BINARY` -> `MOTOROLA` for big-endian cdrdao .bin images).
        if (desc_rewritten) {
            MemoryRandomAccessStream raw_desc_stream(desc_logical_name, rewritten_desc_bytes);
            ProgressRandomAccessStream desc_stream(
                raw_desc_stream, total_bytes, grand_total_bytes, options.onBytesProgress, options.cancelFlag);
            library.writeDiscDataFile(tx, disc_uid, desc_logical_name, desc_stream);
            total_bytes += raw_desc_stream.size();
        } else {
            LocalFileRandomAccessStream raw_desc_stream(desc_path, desc_logical_name);
            ProgressRandomAccessStream desc_stream(
                raw_desc_stream, total_bytes, grand_total_bytes, options.onBytesProgress, options.cancelFlag);
            library.writeDiscDataFile(tx, disc_uid, desc_logical_name, desc_stream);
            total_bytes += raw_desc_stream.size();
        }
        ++copied_files;

        // Write every companion audio/data file.
        std::vector<std::string> logical_data_files;
        logical_data_files.reserve(resolved_data_files.size());
        for (const auto& [logical_name, file_path] : resolved_data_files) {
            check_cancelled();
            LocalFileRandomAccessStream raw_data_stream(file_path, logical_name);
            ProgressRandomAccessStream data_stream(
                raw_data_stream, total_bytes, grand_total_bytes, options.onBytesProgress, options.cancelFlag);
            library.writeDiscDataFile(tx, disc_uid, logical_name, data_stream);
            total_bytes += raw_data_stream.size();
            logical_data_files.push_back(logical_name);
            ++copied_files;
        }
        if (options.onBytesProgress) {
            options.onBytesProgress(total_bytes, std::max(total_bytes, grand_total_bytes));
        }

        const AudioEncoding encoding = detect_audio_encoding(desc_fmt, logical_data_files, has_big_endian_pcm);
        std::string fmt_id = (desc_fmt == DescriptorFormat::Cue) ? "cue+" : "toc+";
        switch (encoding) {
            case AudioEncoding::Flac: fmt_id += "flac"; break;
            case AudioEncoding::Wav: fmt_id += "wav"; break;
            case AudioEncoding::RawPcmBe:
            case AudioEncoding::RawPcmLe: fmt_id += "bin"; break;
        }

        library.registerDiscDataFormat(tx, disc_uid, DiscDataFormat{
            .formatId = std::move(fmt_id),
            .descriptor = desc_fmt,
            .encoding = encoding,
            .descriptorFilename = desc_logical_name,
            .dataFiles = std::move(logical_data_files),
            .totalBytes = total_bytes,
            .lossless = true,
        });

        // Attach local & remote artwork (auto-generating 256px and 512px thumbnails in staging).
        std::size_t attached_art = 0;
        for (const auto& art : enriched.artworks) {
            try {
                (void)library.putDiscImage(tx, disc_uid, ArtworkWriteRequest{
                    .role = art.role,
                    .index = art.index,
                    .label = art.label,
                    .subtitle = art.subtitle,
                    .mimeType = art.mimeType,
                    .data = art.data,
                });
                ++attached_art;
            } catch (const std::exception& ex) {
                enriched.warnings.push_back(
                    "Skipped artwork '" + art.subtitle + "': " + ex.what());
            }
        }

        check_cancelled();
        report("Committing transaction...");
        const std::uint64_t new_rev = library.commitTransaction(tx);

        return ImportResult{
            .discUid = disc_uid,
            .tocSignature = toc_sig,
            .title = enriched.discMetadata.title,
            .performer = enriched.discMetadata.performer,
            .catalogRevision = new_rev,
            .copiedFileCount = copied_files,
            .artworkCount = attached_art,
            .articleCount = enriched.editorialArticles.size(),
            .warnings = std::move(enriched.warnings),
        };
    } catch (...) {
        library.abortTransaction(tx);
        throw;
    }
}

} // namespace mycds::library
