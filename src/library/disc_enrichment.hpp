#pragma once

#include "domain/disc_info.hpp"
#include "domain/disc_metadata.hpp"
#include "domain/track_info.hpp"
#include "library/http_client.hpp"
#include "library/library_types.hpp"
#include "metadata/cddb_provider.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mycds::library {

struct DiscoveredArtwork {
    ArtworkRole role{ArtworkRole::FrontCover};
    std::uint32_t index{0};
    std::string label{};
    std::string subtitle{};
    std::string mimeType{"image/jpeg"};
    std::vector<std::byte> data{};
};

struct LocalCompanionAssets {
    std::optional<MetadataRecord> sidecarMetadata{};
    std::filesystem::path sidecarPath{};
    std::vector<DiscoveredArtwork> artworks{};
};

struct EnrichmentOptions {
    bool enableCddb{true};
    bool enableMusicBrainz{true};
    bool enableCoverArtArchive{true};
    bool enableWikipedia{true};
    std::string cddbUrl{}; // Empty = default GnuDB endpoint
    std::string userAgent{"MyCDs/0.1.0 (https://github.com/mycds)"};
    long connectTimeoutMs{5000};
    long requestTimeoutMs{10000};
};

struct EnrichmentResult {
    mycds::DiscMetadata discMetadata{};
    std::vector<mycds::TrackMetadata> trackMetadata{};
    std::vector<EditorialArticle> editorialArticles{};
    std::vector<DiscoveredArtwork> artworks{};
    std::string musicBrainzReleaseId{};
    std::string wikipediaPageUrl{};
    std::vector<std::string> warnings{};
};

/// Scans the directory containing `descriptor_path` for an adjacent `.mycds.json`
/// sidecar (or cached CDDB sidecar) and conventional artwork scan filenames
/// (`cover.*`, `front.*`, `back.*`, `inlay.*`, `disc.*`, `cd.*`, `booklet*.*`, `scans/*`).
[[nodiscard]] LocalCompanionAssets scan_local_companion_assets(
    const std::filesystem::path& descriptor_path,
    std::string_view cddb_disc_id = {});

/// Builds the MusicBrainz WS/2 TOC lookup URL for a Red Book disc layout.
[[nodiscard]] std::string build_musicbrainz_toc_url(
    const mycds::DiscInfo& disc_info,
    const std::vector<mycds::TrackInfo>& tracks);

/// Queries MusicBrainz WS/2 by TOC and parses release metadata + Wikipedia relation URL.
struct MusicBrainzLookupResult {
    bool found{false};
    std::string releaseId{};
    mycds::DiscMetadata discMetadata{};
    std::vector<mycds::TrackMetadata> trackMetadata{};
    std::string wikipediaUrl{};
};

[[nodiscard]] MusicBrainzLookupResult query_musicbrainz_by_toc(
    IHttpClient& http,
    const mycds::DiscInfo& disc_info,
    const std::vector<mycds::TrackInfo>& tracks,
    const EnrichmentOptions& options = {});

/// Returns true if `candidate` image bytes have strictly higher pixel resolution
/// (width * height) than `existing`. Returns false if dimensions cannot be probed
/// or if `candidate` is equal/smaller.
[[nodiscard]] bool is_higher_quality_image(
    std::span<const std::byte> candidate,
    std::span<const std::byte> existing);

/// Fetches missing (or higher-resolution replacement) artwork roles from Cover Art
/// Archive for a MusicBrainz release MBID.
[[nodiscard]] std::vector<DiscoveredArtwork> fetch_cover_art_archive(
    IHttpClient& http,
    std::string_view release_mbid,
    const std::vector<DiscoveredArtwork>& existing_artworks,
    const EnrichmentOptions& options = {});

/// Fetches an album summary article from the Wikipedia REST v1 summary API.
[[nodiscard]] std::optional<EditorialArticle> fetch_wikipedia_summary(
    IHttpClient& http,
    std::string_view wikipedia_url_or_title,
    std::string_view artist_fallback,
    std::string_view album_fallback,
    const EnrichmentOptions& options = {});

/// Returns the default local enrichment cache root:
///   $XDG_CACHE_HOME/mycds/enrichment  (or ~/.cache/mycds/enrichment).
[[nodiscard]] std::filesystem::path default_enrichment_cache_root();

/// Loads a previously cached EnrichmentResult for `toc_signature`, or std::nullopt
/// if absent, corrupt, or incomplete.
[[nodiscard]] std::optional<EnrichmentResult> load_enrichment_cache(
    std::string_view toc_signature,
    const std::filesystem::path& cache_root = default_enrichment_cache_root());

/// Persists an EnrichmentResult (metadata, editorial articles, and artwork bytes)
/// under `<cache_root>/<toc_signature>/` using atomic file writes.
/// Skips marking the entry complete if MusicBrainz or Cover Art Archive failed.
void save_enrichment_cache(
    std::string_view toc_signature,
    const EnrichmentResult& result,
    const std::filesystem::path& cache_root = default_enrichment_cache_root());

/// Orchestrates fault-tolerant metadata, artwork, and editorial enrichment.
/// Network errors never throw; they are collected in `EnrichmentResult::warnings`.
class DiscEnrichmentPipeline {
public:
    explicit DiscEnrichmentPipeline(
        std::shared_ptr<IHttpClient> http_client = nullptr,
        std::shared_ptr<mycds::CddbHttpTransport> cddb_transport = nullptr);

    [[nodiscard]] EnrichmentResult enrich(
        const mycds::DiscInfo& disc_info,
        const std::vector<mycds::TrackInfo>& tracks,
        const mycds::DiscMetadata& embedded_disc_meta,
        const std::vector<mycds::TrackMetadata>& embedded_track_meta,
        const LocalCompanionAssets& local_assets,
        const EnrichmentOptions& options = {}) const;

private:
    std::shared_ptr<IHttpClient> http_client_;
    std::shared_ptr<mycds::CddbHttpTransport> cddb_transport_;
};

} // namespace mycds::library
