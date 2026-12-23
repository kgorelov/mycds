#include "library/disc_enrichment.hpp"

#include "library/library_json.hpp"
#include "metadata/cddb_disc_id.hpp"
#include "metadata/metadata_matcher.hpp"
#include "metadata/metadata_store.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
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

std::string extension_to_mime_type(std::string_view ext) {
    const std::string lower = to_lower_ascii(ext);
    if (lower == ".png") return "image/png";
    if (lower == ".webp") return "image/webp";
    if (lower == ".gif") return "image/gif";
    return "image/jpeg";
}

bool is_supported_image_ext(const fs::path& p) {
    const std::string ext = to_lower_ascii(p.extension().string());
    return ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".webp";
}

std::vector<std::byte> read_file_bytes_checked(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        return {};
    }
    const auto sz = in.tellg();
    if (sz <= 0) {
        return {};
    }
    in.seekg(0, std::ios::beg);
    std::vector<std::byte> bytes(static_cast<std::size_t>(sz));
    in.read(reinterpret_cast<char*>(bytes.data()), sz);
    if (!in.good()) {
        return {};
    }
    return bytes;
}

std::optional<ArtworkRole> classify_artwork_stem(std::string_view stem_lower) {
    if (stem_lower == "cover" || stem_lower == "folder" || stem_lower == "front" ||
        stem_lower.rfind("front_", 0) == 0 || stem_lower.rfind("cover_", 0) == 0) {
        return ArtworkRole::FrontCover;
    }
    if (stem_lower == "back" || stem_lower == "inlay" || stem_lower == "tray" ||
        stem_lower.rfind("back_", 0) == 0 || stem_lower.rfind("inlay_", 0) == 0) {
        return ArtworkRole::BackInlay;
    }
    if (stem_lower == "disc" || stem_lower == "cd" || stem_lower == "medium" ||
        stem_lower.rfind("disc_", 0) == 0 || stem_lower.rfind("cd_", 0) == 0) {
        return ArtworkRole::DiscArt;
    }
    if (stem_lower.rfind("booklet", 0) == 0) {
        return ArtworkRole::Booklet;
    }
    if (stem_lower.rfind("matrix", 0) == 0) {
        return ArtworkRole::Matrix;
    }
    return std::nullopt;
}

const char* default_label_for_role(ArtworkRole role) {
    switch (role) {
        case ArtworkRole::FrontCover: return "Front Cover";
        case ArtworkRole::BackInlay: return "Back Inlay";
        case ArtworkRole::Booklet: return "Booklet Spread";
        case ArtworkRole::DiscArt: return "CD Disc Art";
        case ArtworkRole::Matrix: return "Matrix Scan";
        case ArtworkRole::Other: return "Artwork";
    }
    return "Artwork";
}

bool has_artwork_role(const std::vector<DiscoveredArtwork>& arts, ArtworkRole role) {
    return std::any_of(arts.begin(), arts.end(),
                       [role](const DiscoveredArtwork& a) { return a.role == role; });
}

void merge_disc_metadata(mycds::DiscMetadata& dst, const mycds::DiscMetadata& src) {
    if (dst.title.empty() && !src.title.empty()) dst.title = src.title;
    if (dst.performer.empty() && !src.performer.empty()) dst.performer = src.performer;
    if (dst.songwriter.empty() && !src.songwriter.empty()) dst.songwriter = src.songwriter;
    if (dst.catalog.empty() && !src.catalog.empty()) dst.catalog = src.catalog;
    if (dst.genre.empty() && !src.genre.empty()) dst.genre = src.genre;
    if (!dst.releaseYear.has_value() && src.releaseYear.has_value()) dst.releaseYear = src.releaseYear;
    if (dst.databaseProvider.empty() && !src.databaseProvider.empty()) dst.databaseProvider = src.databaseProvider;
    if (dst.databaseDiscId.empty() && !src.databaseDiscId.empty()) dst.databaseDiscId = src.databaseDiscId;
    if (dst.externalRecordId.empty() && !src.externalRecordId.empty()) dst.externalRecordId = src.externalRecordId;
    if (dst.lookupTimestamp.empty() && !src.lookupTimestamp.empty()) dst.lookupTimestamp = src.lookupTimestamp;
    if (dst.comment.empty() && !src.comment.empty()) dst.comment = src.comment;
}

void merge_track_metadata(
    std::vector<mycds::TrackMetadata>& dst,
    const std::vector<mycds::TrackMetadata>& src) {
    for (const auto& s : src) {
        auto it = std::find_if(dst.begin(), dst.end(),
                               [&](const mycds::TrackMetadata& d) { return d.trackNumber == s.trackNumber; });
        if (it == dst.end()) {
            dst.push_back(s);
            continue;
        }
        if (it->title.empty() && !s.title.empty()) it->title = s.title;
        if (it->performer.empty() && !s.performer.empty()) it->performer = s.performer;
        if (it->songwriter.empty() && !s.songwriter.empty()) it->songwriter = s.songwriter;
        if (it->isrc.empty() && !s.isrc.empty()) it->isrc = s.isrc;
    }
    std::sort(dst.begin(), dst.end(),
              [](const mycds::TrackMetadata& a, const mycds::TrackMetadata& b) {
                  return a.trackNumber < b.trackNumber;
              });
}

std::string extract_artist_credit(const JsonValue& obj) {
    const JsonValue* arr = obj.get_array("artist-credit");
    if (!arr) {
        return {};
    }
    std::string out;
    for (const auto& item : arr->array_val) {
        if (item.type != JsonValue::Type::Object) continue;
        if (const auto name = item.get_string("name")) {
            out += *name;
        } else if (const JsonValue* artist = item.get_object("artist")) {
            if (const auto an = artist->get_string("name")) {
                out += *an;
            }
        }
        if (const auto join = item.get_string("joinphrase")) {
            out += *join;
        }
    }
    return out;
}

std::optional<int> extract_year_from_date(std::string_view date_str) {
    if (date_str.size() < 4U) {
        return std::nullopt;
    }
    int year = 0;
    for (std::size_t i = 0; i < 4U; ++i) {
        if (date_str[i] < '0' || date_str[i] > '9') {
            return std::nullopt;
        }
        year = year * 10 + (date_str[i] - '0');
    }
    if (year >= 1900 && year <= 2100) {
        return year;
    }
    return std::nullopt;
}

std::string extract_wikipedia_title_from_url(std::string_view url) {
    const std::size_t marker = url.find("/wiki/");
    if (marker == std::string_view::npos) {
        return {};
    }
    return std::string(url.substr(marker + 6U));
}

} // namespace

LocalCompanionAssets scan_local_companion_assets(
    const fs::path& descriptor_path,
    std::string_view cddb_disc_id) {
    LocalCompanionAssets result{};
    const fs::path dir = descriptor_path.has_parent_path()
        ? descriptor_path.parent_path()
        : fs::current_path();
    std::error_code ec;

    // 1. Check adjacent `<stem>.mycds.json` sidecar, then cached CDDB JSON.
    const fs::path adjacent_sidecar = dir / (descriptor_path.stem().string() + ".mycds.json");
    if (mycds::MetadataStore::exists(adjacent_sidecar)) {
        try {
            result.sidecarMetadata = mycds::MetadataStore::loadSidecar(adjacent_sidecar);
            result.sidecarPath = adjacent_sidecar;
        } catch (...) {
        }
    } else if (!cddb_disc_id.empty()) {
        fs::path cache_root;
        if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && xdg[0] != '\0') {
            cache_root = fs::path(xdg);
        } else if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
            cache_root = fs::path(home) / ".cache";
        }
        if (!cache_root.empty()) {
            const fs::path cached = cache_root / "mycds" / "cddb" / (std::string(cddb_disc_id) + ".json");
            if (mycds::MetadataStore::exists(cached)) {
                try {
                    result.sidecarMetadata = mycds::MetadataStore::loadSidecar(cached);
                    result.sidecarPath = cached;
                } catch (...) {
                }
            }
        }
    }

    // 2. Scan descriptor directory and optional `scans/` subdirectory for artwork.
    std::vector<fs::path> scan_dirs = {dir};
    const fs::path scans_subdir = dir / "scans";
    if (fs::exists(scans_subdir, ec) && fs::is_directory(scans_subdir, ec)) {
        scan_dirs.push_back(scans_subdir);
    }

    std::map<ArtworkRole, std::uint32_t> next_index_by_role;
    for (const auto& sdir : scan_dirs) {
        std::vector<fs::path> candidates;
        for (const auto& entry : fs::directory_iterator(sdir, ec)) {
            if (!entry.is_regular_file(ec) || !is_supported_image_ext(entry.path())) {
                continue;
            }
            candidates.push_back(entry.path());
        }
        std::sort(candidates.begin(), candidates.end());
        for (const auto& img_path : candidates) {
            const std::string stem_lower = to_lower_ascii(img_path.stem().string());
            const auto role = classify_artwork_stem(stem_lower);
            if (!role.has_value()) {
                continue;
            }
            const auto bytes = read_file_bytes_checked(img_path);
            if (bytes.empty()) {
                continue;
            }
            const std::uint32_t idx = next_index_by_role[*role]++;
            result.artworks.push_back(DiscoveredArtwork{
                .role = *role,
                .index = idx,
                .label = default_label_for_role(*role),
                .subtitle = img_path.filename().string(),
                .mimeType = extension_to_mime_type(img_path.extension().string()),
                .data = std::move(bytes),
            });
        }
    }

    return result;
}

std::string build_musicbrainz_toc_url(
    const mycds::DiscInfo& disc_info,
    const std::vector<mycds::TrackInfo>& tracks) {
    if (tracks.empty()) {
        return {};
    }
    std::vector<const mycds::TrackInfo*> ordered;
    ordered.reserve(tracks.size());
    for (const auto& t : tracks) {
        ordered.push_back(&t);
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const mycds::TrackInfo* a, const mycds::TrackInfo* b) {
                  return a->number < b->number;
              });

    std::ostringstream oss;
    oss << "https://musicbrainz.org/ws/2/discid/-?toc="
        << ordered.front()->number << '+'
        << ordered.back()->number << '+'
        << (disc_info.endLba + mycds::kCddbLeadInFrameOffset);
    for (const auto* t : ordered) {
        oss << '+' << (t->index01Lba + mycds::kCddbLeadInFrameOffset);
    }
    oss << "&inc=recordings+artists+url-rels&fmt=json";
    return oss.str();
}

MusicBrainzLookupResult query_musicbrainz_by_toc(
    IHttpClient& http,
    const mycds::DiscInfo& disc_info,
    const std::vector<mycds::TrackInfo>& tracks,
    const EnrichmentOptions& options) {
    MusicBrainzLookupResult out{};
    const std::string url = build_musicbrainz_toc_url(disc_info, tracks);
    if (url.empty()) {
        return out;
    }

    const HttpResponse resp = http.get(
        url,
        options.userAgent,
        options.connectTimeoutMs,
        options.requestTimeoutMs);
    if (resp.statusCode == 404 || !resp.ok()) {
        return out;
    }

    const auto root = parse_json(resp.bodyAsString());
    if (!root.has_value() || root->type != JsonValue::Type::Object) {
        return out;
    }
    const JsonValue* releases = root->get_array("releases");
    if (!releases || releases->array_val.empty()) {
        return out;
    }

    // Pick the first release whose media track count matches our disc.
    const JsonValue* chosen = nullptr;
    const JsonValue* chosen_media = nullptr;
    for (const auto& rel : releases->array_val) {
        if (rel.type != JsonValue::Type::Object) continue;
        const JsonValue* media_arr = rel.get_array("media");
        if (!media_arr) continue;
        for (const auto& med : media_arr->array_val) {
            if (med.type != JsonValue::Type::Object) continue;
            const JsonValue* trks = med.get_array("tracks");
            if (trks && trks->array_val.size() == tracks.size()) {
                chosen = &rel;
                chosen_media = &med;
                break;
            }
        }
        if (chosen) break;
    }
    if (!chosen) {
        chosen = &releases->array_val.front();
        if (const JsonValue* media_arr = chosen->get_array("media");
            media_arr && !media_arr->array_val.empty()) {
            chosen_media = &media_arr->array_val.front();
        }
    }

    out.found = true;
    if (const auto id = chosen->get_string("id")) out.releaseId = std::string(*id);
    if (const auto title = chosen->get_string("title")) out.discMetadata.title = std::string(*title);
    out.discMetadata.performer = extract_artist_credit(*chosen);
    if (const auto date = chosen->get_string("date")) {
        out.discMetadata.releaseYear = extract_year_from_date(*date);
    }
    out.discMetadata.databaseProvider = "musicbrainz";
    out.discMetadata.externalRecordId = out.releaseId;
    out.discMetadata.lookupTimestamp = current_utc_iso8601();

    if (chosen_media) {
        if (const JsonValue* trks = chosen_media->get_array("tracks")) {
            for (const auto& trk : trks->array_val) {
                if (trk.type != JsonValue::Type::Object) continue;
                mycds::TrackMetadata tm{};
                tm.trackNumber = static_cast<int>(trk.get_int("position").value_or(
                    static_cast<std::int64_t>(out.trackMetadata.size() + 1U)));
                if (const auto t = trk.get_string("title")) tm.title = std::string(*t);
                tm.performer = extract_artist_credit(trk);
                out.trackMetadata.push_back(std::move(tm));
            }
        }
    }

    if (const JsonValue* rels = chosen->get_array("relations")) {
        for (const auto& r : rels->array_val) {
            if (r.type != JsonValue::Type::Object) continue;
            if (r.get_string("type") == std::optional<std::string_view>("wikipedia")) {
                if (const JsonValue* url_obj = r.get_object("url")) {
                    if (const auto res = url_obj->get_string("resource")) {
                        out.wikipediaUrl = std::string(*res);
                        break;
                    }
                }
            }
        }
    }

    return out;
}

std::vector<DiscoveredArtwork> fetch_cover_art_archive(
    IHttpClient& http,
    std::string_view release_mbid,
    const std::vector<DiscoveredArtwork>& existing_artworks,
    const EnrichmentOptions& options) {
    std::vector<DiscoveredArtwork> fetched;
    if (release_mbid.empty()) {
        return fetched;
    }

    const std::string index_url =
        "https://coverartarchive.org/release/" + std::string(release_mbid);
    const HttpResponse index_resp = http.get(
        index_url,
        options.userAgent,
        options.connectTimeoutMs,
        options.requestTimeoutMs);
    if (!index_resp.ok()) {
        return fetched;
    }

    const auto root = parse_json(index_resp.bodyAsString());
    if (!root.has_value()) {
        return fetched;
    }
    const JsonValue* images = root->get_array("images");
    if (!images) {
        return fetched;
    }

    std::map<ArtworkRole, std::uint32_t> role_counts;
    for (const auto& img : images->array_val) {
        if (img.type != JsonValue::Type::Object) continue;
        const auto img_url = img.get_string("image");
        if (!img_url.has_value() || img_url->empty()) continue;

        ArtworkRole role = ArtworkRole::Other;
        if (img.get_bool("front").value_or(false)) {
            role = ArtworkRole::FrontCover;
        } else if (img.get_bool("back").value_or(false)) {
            role = ArtworkRole::BackInlay;
        } else if (const JsonValue* types = img.get_array("types")) {
            for (const auto& t : types->array_val) {
                if (t.type != JsonValue::Type::String) continue;
                const std::string tl = to_lower_ascii(t.string_val);
                if (tl == "front") role = ArtworkRole::FrontCover;
                else if (tl == "back") role = ArtworkRole::BackInlay;
                else if (tl == "medium") role = ArtworkRole::DiscArt;
                else if (tl == "booklet") role = ArtworkRole::Booklet;
                else if (tl == "matrix/runout") role = ArtworkRole::Matrix;
            }
        }

        // Do not overwrite user-provided local scans for the same role.
        if (has_artwork_role(existing_artworks, role)) {
            continue;
        }
        // Cap downloaded booklet pages to 4 to keep imports fast.
        if (role == ArtworkRole::Booklet && role_counts[role] >= 4U) {
            continue;
        }
        if (role != ArtworkRole::Booklet && role_counts[role] >= 1U) {
            continue;
        }
        if (role == ArtworkRole::Other) {
            continue;
        }

        const HttpResponse img_resp = http.get(
            std::string(*img_url),
            options.userAgent,
            options.connectTimeoutMs,
            options.requestTimeoutMs);
        if (!img_resp.ok() || img_resp.body.empty()) {
            continue;
        }

        fetched.push_back(DiscoveredArtwork{
            .role = role,
            .index = role_counts[role]++,
            .label = default_label_for_role(role),
            .subtitle = "Cover Art Archive",
            .mimeType = img_resp.contentType.empty() ? "image/jpeg" : img_resp.contentType,
            .data = img_resp.body,
        });
    }

    return fetched;
}

std::optional<EditorialArticle> fetch_wikipedia_summary(
    IHttpClient& http,
    std::string_view wikipedia_url_or_title,
    std::string_view artist_fallback,
    std::string_view album_fallback,
    const EnrichmentOptions& options) {
    std::string page_title;
    if (!wikipedia_url_or_title.empty()) {
        if (wikipedia_url_or_title.find("/wiki/") != std::string_view::npos) {
            page_title = extract_wikipedia_title_from_url(wikipedia_url_or_title);
        } else {
            page_title = url_encode(wikipedia_url_or_title);
        }
    } else if (!album_fallback.empty()) {
        std::string slug(album_fallback);
        std::replace(slug.begin(), slug.end(), ' ', '_');
        page_title = url_encode(slug);
    }

    if (page_title.empty()) {
        return std::nullopt;
    }

    const std::string api_url =
        "https://en.wikipedia.org/api/rest_v1/page/summary/" + page_title;
    const HttpResponse resp = http.get(
        api_url,
        options.userAgent,
        options.connectTimeoutMs,
        options.requestTimeoutMs);
    if (!resp.ok()) {
        return std::nullopt;
    }

    const auto root = parse_json(resp.bodyAsString());
    if (!root.has_value() || root->type != JsonValue::Type::Object) {
        return std::nullopt;
    }
    const auto extract = root->get_string("extract");
    if (!extract.has_value() || extract->empty()) {
        return std::nullopt;
    }

    // If fetched via fallback title without a MusicBrainz link, guard lightly against unrelated disambig pages.
    if (wikipedia_url_or_title.empty() && !artist_fallback.empty()) {
        const std::string type = std::string(root->get_string("type").value_or(""));
        if (type == "disambiguation") {
            return std::nullopt;
        }
    }

    std::string source_url;
    if (const JsonValue* content_urls = root->get_object("content_urls")) {
        if (const JsonValue* desktop = content_urls->get_object("desktop")) {
            if (const auto page = desktop->get_string("page")) {
                source_url = std::string(*page);
            }
        }
    }

    return EditorialArticle{
        .sourceName = "Wikipedia",
        .sourceUrl = std::move(source_url),
        .language = "en",
        .text = std::string(*extract),
    };
}

DiscEnrichmentPipeline::DiscEnrichmentPipeline(
    std::shared_ptr<IHttpClient> http_client,
    std::shared_ptr<mycds::CddbHttpTransport> cddb_transport)
    : http_client_(http_client ? std::move(http_client) : std::make_shared<CurlHttpClient>()),
      cddb_transport_(cddb_transport ? std::move(cddb_transport) : std::make_shared<mycds::CurlCddbHttpTransport>()) {}

EnrichmentResult DiscEnrichmentPipeline::enrich(
    const mycds::DiscInfo& disc_info,
    const std::vector<mycds::TrackInfo>& tracks,
    const mycds::DiscMetadata& embedded_disc_meta,
    const std::vector<mycds::TrackMetadata>& embedded_track_meta,
    const LocalCompanionAssets& local_assets,
    const EnrichmentOptions& options) const {
    EnrichmentResult result{};
    result.artworks = local_assets.artworks;

    // Precedence: local sidecar > MusicBrainz > CDDB > embedded descriptor metadata.
    if (local_assets.sidecarMetadata.has_value()) {
        merge_disc_metadata(result.discMetadata, local_assets.sidecarMetadata->disc);
        merge_track_metadata(result.trackMetadata, local_assets.sidecarMetadata->tracks);
    }

    if (options.enableMusicBrainz) {
        try {
            const auto mb = query_musicbrainz_by_toc(*http_client_, disc_info, tracks, options);
            if (mb.found) {
                result.musicBrainzReleaseId = mb.releaseId;
                result.wikipediaPageUrl = mb.wikipediaUrl;
                merge_disc_metadata(result.discMetadata, mb.discMetadata);
                merge_track_metadata(result.trackMetadata, mb.trackMetadata);
            }
        } catch (const std::exception& ex) {
            result.warnings.push_back(std::string("MusicBrainz lookup skipped: ") + ex.what());
        }
    }

    if (options.enableCddb &&
        (result.discMetadata.title.empty() || result.discMetadata.performer.empty() ||
         result.trackMetadata.empty())) {
        try {
            mycds::CddbClientConfig cddb_cfg{};
            if (!options.cddbUrl.empty()) {
                cddb_cfg.endpointUrl = options.cddbUrl;
            }
            cddb_cfg.connectTimeoutMs = options.connectTimeoutMs;
            cddb_cfg.requestTimeoutMs = options.requestTimeoutMs;

            mycds::CddbCompatibleProvider provider(cddb_cfg, cddb_transport_);
            const auto candidates = provider.search(disc_info, tracks);
            for (const auto& cand : candidates) {
                const auto record = provider.fetch(cand, disc_info, tracks);
                const auto validation = mycds::MetadataMatcher::validate(disc_info, tracks, record);
                if (validation.valid) {
                    merge_disc_metadata(result.discMetadata, record.disc);
                    merge_track_metadata(result.trackMetadata, record.tracks);
                    break;
                }
            }
        } catch (const std::exception& ex) {
            result.warnings.push_back(std::string("CDDB lookup skipped: ") + ex.what());
        }
    }

    // Finally fill any remaining gaps from embedded descriptor CD-TEXT / CUE tags.
    merge_disc_metadata(result.discMetadata, embedded_disc_meta);
    merge_track_metadata(result.trackMetadata, embedded_track_meta);

    if (options.enableCoverArtArchive && !result.musicBrainzReleaseId.empty()) {
        try {
            auto remote_art = fetch_cover_art_archive(
                *http_client_,
                result.musicBrainzReleaseId,
                result.artworks,
                options);
            result.artworks.insert(
                result.artworks.end(),
                std::make_move_iterator(remote_art.begin()),
                std::make_move_iterator(remote_art.end()));
        } catch (const std::exception& ex) {
            result.warnings.push_back(std::string("Cover Art Archive skipped: ") + ex.what());
        }
    }

    if (options.enableWikipedia &&
        (!result.wikipediaPageUrl.empty() || !result.discMetadata.title.empty())) {
        try {
            if (auto article = fetch_wikipedia_summary(
                    *http_client_,
                    result.wikipediaPageUrl,
                    result.discMetadata.performer,
                    result.discMetadata.title,
                    options)) {
                result.editorialArticles.push_back(std::move(*article));
            }
        } catch (const std::exception& ex) {
            result.warnings.push_back(std::string("Wikipedia lookup skipped: ") + ex.what());
        }
    }

    return result;
}

} // namespace mycds::library
