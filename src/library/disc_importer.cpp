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
#include <fstream>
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

std::vector<std::string> extract_quoted_filenames_from_descriptor(
    const fs::path& descriptor_path,
    DescriptorFormat format) {
    std::ifstream in(descriptor_path, std::ios::binary);
    if (!in.is_open()) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Failed to open descriptor file: '" + descriptor_path.string() + "'");
    }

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

AudioEncoding detect_audio_encoding(
    DescriptorFormat desc_fmt,
    const std::vector<std::string>& data_filenames) {
    for (const auto& name : data_filenames) {
        const std::string ext = to_lower_ascii(fs::path(name).extension().string());
        if (ext == ".flac") return AudioEncoding::Flac;
        if (ext == ".wav" || ext == ".wave") return AudioEncoding::Wav;
    }
    return (desc_fmt == DescriptorFormat::Toc) ? AudioEncoding::RawPcmBe : AudioEncoding::RawPcmLe;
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
    if (desc_path.empty() || !fs::exists(desc_path, ec) || !fs::is_regular_file(desc_path, ec)) {
        throw LibraryError(
            LibraryErrorKind::NotFound,
            "Descriptor file not found: '" + desc_path.string() + "'");
    }

    const std::string ext = to_lower_ascii(desc_path.extension().string());
    DescriptorFormat desc_fmt = DescriptorFormat::Cue;
    if (ext == ".cue") {
        desc_fmt = DescriptorFormat::Cue;
    } else if (ext == ".toc") {
        desc_fmt = DescriptorFormat::Toc;
    } else {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "Unsupported disc descriptor format '" + ext + "' (expected .cue or .toc)");
    }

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

    // 3. Run metadata / artwork / editorial enrichment.
    EnrichmentResult enriched{};
    if (options.enrich) {
        report("Enriching metadata and artwork...");
        enriched = enrichment_pipeline_->enrich(
            disc_info,
            tracks,
            embedded_disc_meta,
            embedded_track_meta,
            local_assets,
            options.enrichmentOptions);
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

    // 4. Resolve companion data files on disk.
    const fs::path base_dir = desc_path.has_parent_path() ? desc_path.parent_path() : fs::current_path();
    const std::vector<std::string> raw_data_names =
        extract_quoted_filenames_from_descriptor(desc_path, desc_fmt);
    if (raw_data_names.empty()) {
        throw LibraryError(
            LibraryErrorKind::CorruptData,
            "No backing audio/data files referenced in '" + desc_path.string() + "'");
    }

    std::vector<std::pair<std::string, fs::path>> resolved_data_files;
    resolved_data_files.reserve(raw_data_names.size());
    for (const auto& raw_name : raw_data_names) {
        const fs::path resolved = resolve_companion_file(base_dir, raw_name);
        resolved_data_files.emplace_back(resolved.filename().string(), resolved);
    }

    // 5. Execute transactional staging & atomic commit.
    report("Staging disc files...");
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

        // Write descriptor file preserving its original filename.
        const std::string desc_logical_name = desc_path.filename().string();
        LocalFileRandomAccessStream desc_stream(desc_path, desc_logical_name);
        library.writeDiscDataFile(tx, disc_uid, desc_logical_name, desc_stream);
        total_bytes += desc_stream.size();
        ++copied_files;

        // Write every companion audio/data file.
        std::vector<std::string> logical_data_files;
        logical_data_files.reserve(resolved_data_files.size());
        for (const auto& [logical_name, file_path] : resolved_data_files) {
            LocalFileRandomAccessStream data_stream(file_path, logical_name);
            library.writeDiscDataFile(tx, disc_uid, logical_name, data_stream);
            total_bytes += data_stream.size();
            logical_data_files.push_back(logical_name);
            ++copied_files;
        }

        const AudioEncoding encoding = detect_audio_encoding(desc_fmt, logical_data_files);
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
