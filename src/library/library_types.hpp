#pragma once

#include "domain/audio_format.hpp"
#include "domain/disc_info.hpp"
#include "domain/disc_metadata.hpp"
#include "domain/track_info.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace mycds::library {

enum class LibraryType {
    LocalFilesystem,
    Mock,
    RemoteObjectStore // Reserved for cloud/S3 milestone
};

struct LibraryInfo {
    std::string libraryId{};       // Immutable UUIDv4 stored in library root manifest
    std::string displayName{};     // User-facing name, e.g. "Home Archive HDD"
    LibraryType type{LibraryType::LocalFilesystem};
    bool readOnly{false};
    bool online{true};             // False when external drive is unmounted or cloud unreachable
    std::uint64_t catalogRevision{0};

    // Backend-specific configuration / location descriptor
    std::string uriOrPath{};       // e.g. "/mnt/music_hdd/MyCDs" or "s3://my-bucket/cds"
    std::map<std::string, std::string> backendOptions{};
};

enum class DiscKind {
    Cdda,          // Red Book Compact Disc Digital Audio (including mixed-mode audio+data)
    MetadataOnly   // Valid layout & metadata without audio stream (used by MockLibrary / tests)
    // Future: Sacd, DvdAudio, VideoCd
};

enum class DescriptorFormat {
    Toc,           // cdrdao .toc descriptor
    Cue            // .cue sheet descriptor
};

enum class AudioEncoding {
    RawPcmLe,      // Uncompressed 2352-byte S16LE sectors (.bin / .img)
    RawPcmBe,      // Uncompressed 2352-byte S16BE sectors (cdrdao default .bin)
    Flac,          // Lossless FLAC audio backing referenced by .cue / .toc
    Wav            // Uncompressed RIFF WAV referenced by .cue / .toc
};

struct DiscDataFormat {
    std::string formatId{};               // e.g. "toc+bin", "cue+flac", "cue+img"
    DescriptorFormat descriptor{DescriptorFormat::Cue};
    AudioEncoding encoding{AudioEncoding::RawPcmLe};
    std::string descriptorFilename{};     // Logical name within disc namespace, e.g. "disc.toc"
    std::vector<std::string> dataFiles{}; // Logical companion files, e.g. {"disc.bin"}
    std::uint64_t totalBytes{0};
    bool lossless{true};
};

enum class ArtworkRole {
    FrontCover,    // Primary jewel-case front cover (role queried by default in Cover Grid)
    BackInlay,     // Tray card / back tracklist artwork
    Booklet,       // Multi-page booklet scans (ordered by index 0..K-1)
    DiscArt,       // Compact disc silkscreen label
    Matrix,        // Inner ring / matrix scan
    Other          // Obi strip, hype sticker, slipcase, etc.
};

enum class ArtworkVariant {
    Original,        // Lossless or original high-res scan as imported
    ThumbnailSmall,  // Max 256x256 px (Library Cover Grid & mini deck badge)
    ThumbnailMedium  // Max 512x512 px (Main Cover Widget & Disk Info viewer preview)
};

struct ArtworkDescriptor {
    ArtworkRole role{ArtworkRole::FrontCover};
    std::uint32_t index{0};       // 0-based ordinal within role (e.g. booklet page number)
    std::string label{};          // e.g. "Front Cover", "Booklet p. 2-3"
    std::string subtitle{};       // e.g. "Primary Jewel Case Booklet Front"
    std::string mimeType{};       // "image/jpeg", "image/png", "image/webp"
    std::uint32_t width{0};
    std::uint32_t height{0};
    std::uint64_t byteSize{0};
    std::string sha256{};
};

struct EditorialArticle {
    std::string sourceName{};     // e.g. "Wikipedia", "Liner Notes", "Music Magazines"
    std::string sourceUrl{};      // Optional attribution URL
    std::string language{"en"};
    std::string text{};           // UTF-8 markdown / plain text body
};

struct DiscSummary {
    std::string discUid{};
    std::uint64_t metaRevision{1};
    std::uint64_t artworkRevision{1};
    DiscKind kind{DiscKind::Cdda};

    std::string title{};
    std::string performer{};
    std::string edition{};        // Optional disambiguator, e.g. "2011 Remaster", "Disc 1"
    std::string genre{};
    std::optional<int> releaseYear{};
    std::string cddbDiscId{};
    std::string tocSignature{};   // Canonical Red Book TOC SHA-256 hex for O(1) duplicate checks
    std::string addedAtIso{};     // ISO-8601 UTC timestamp
    std::string updatedAtIso{};

    int trackCount{0};
    int totalDurationSeconds{0};
    bool hasFrontCover{false};
};

struct DiscRecord {
    std::string discUid{};
    std::uint64_t metaRevision{1};
    std::uint64_t artworkRevision{1};
    DiscKind kind{DiscKind::Cdda};

    std::string edition{};
    std::string addedAtIso{};
    std::string updatedAtIso{};
    std::string tocSignature{};

    // Exact Red Book sector geometry (normalized LBAs, startLba, endLba, index01Lba, pregaps)
    mycds::DiscInfo discInfo{};
    std::vector<mycds::TrackInfo> tracks{};

    // Album & per-track descriptive metadata (CDDB / MusicBrainz / user edits)
    mycds::DiscMetadata discMetadata{};
    std::vector<mycds::TrackMetadata> trackMetadata{};

    // Available data streams, artwork catalog, and DiskInfo articles
    std::vector<DiscDataFormat> formats{};
    std::vector<ArtworkDescriptor> artworks{};
    std::vector<EditorialArticle> editorialArticles{};
};

struct PlaylistItem {
    std::string discUid{};        // Immutable DiscUid within this library
    int trackNumber{1};           // 1-based Red Book track number on that disc

    // Cached display hints (preserved for UI rendering if a referenced disc is missing/deleted)
    std::string cachedTrackTitle{};
    std::string cachedPerformer{};
    std::string cachedAlbumTitle{};
    int cachedDurationSeconds{0};
};

struct PlaylistSummary {
    std::string playlistId{};     // Immutable UUIDv4
    std::uint64_t revision{1};
    std::string name{};
    std::string description{};
    std::size_t itemCount{0};
    int totalDurationSeconds{0};
    std::string updatedAtIso{};
};

struct Playlist {
    PlaylistSummary summary{};
    std::vector<PlaylistItem> items{};
};

struct DiscRevisionEntry {
    std::string discUid{};
    std::uint64_t metaRevision{1};
    std::uint64_t artworkRevision{1};
};

struct ArtworkQuery {
    std::optional<ArtworkRole> role{};       // e.g. ArtworkRole::FrontCover; nullopt = all roles
    std::optional<std::uint32_t> index{};    // e.g. 0 for first image only
    ArtworkVariant variant{ArtworkVariant::Original};
    std::size_t maxCount{0};                 // 0 = unlimited; 1 = return only the first match
};

struct ArtworkPayload {
    ArtworkDescriptor descriptor{};
    ArtworkVariant variant{ArtworkVariant::Original};
    std::vector<std::byte> data{};
};

struct ArtworkWriteRequest {
    ArtworkRole role{ArtworkRole::FrontCover};
    std::uint32_t index{0};
    std::string label{};
    std::string subtitle{};
    std::string mimeType{};                  // "image/jpeg", "image/png", "image/webp"
    std::span<const std::byte> data{};
};

struct DiscMetadataUpdate {
    mycds::DiscMetadata discMetadata{};
    std::vector<mycds::TrackMetadata> trackMetadata{};
    std::string edition{};
    std::vector<EditorialArticle> editorialArticles{};
};

struct DiscCreateParams {
    DiscKind kind{DiscKind::Cdda};
    mycds::DiscInfo discInfo{};
    std::vector<mycds::TrackInfo> tracks{};
    DiscMetadataUpdate metadata{};

    /// When false (default), rejects creation with LibraryError(AlreadyExists, existingUid)
    /// if any disc in the catalog already has the same tocSignature.
    /// When true, metadata.edition must be non-empty and distinct from existing editions
    /// sharing that tocSignature.
    bool allowDuplicateToc{false};
};

struct TransactionId {
    std::string value{};
    std::uint64_t baseCatalogRevision{0};
};

inline DiscSummary make_disc_summary(const DiscRecord& record) {
    DiscSummary summary{};
    summary.discUid = record.discUid;
    summary.metaRevision = record.metaRevision;
    summary.artworkRevision = record.artworkRevision;
    summary.kind = record.kind;
    summary.title = record.discMetadata.title;
    summary.performer = record.discMetadata.performer;
    summary.edition = record.edition;
    summary.genre = record.discMetadata.genre;
    summary.releaseYear = record.discMetadata.releaseYear;
    summary.cddbDiscId = record.discMetadata.databaseDiscId;
    summary.tocSignature = record.tocSignature;
    summary.addedAtIso = record.addedAtIso;
    summary.updatedAtIso = record.updatedAtIso;
    summary.trackCount = static_cast<int>(record.tracks.size());

    std::int64_t total_sectors = 0;
    if (record.discInfo.endLba > record.discInfo.startLba) {
        total_sectors = record.discInfo.endLba - record.discInfo.startLba;
    } else {
        for (const auto& trk : record.tracks) {
            if (trk.endLba > trk.index01Lba) {
                total_sectors += (trk.endLba - trk.index01Lba);
            }
        }
    }
    summary.totalDurationSeconds = static_cast<int>(
        total_sectors / static_cast<std::int64_t>(mycds::AudioFormat::kSectorsPerSecond));

    for (const auto& art : record.artworks) {
        if (art.role == ArtworkRole::FrontCover) {
            summary.hasFrontCover = true;
            break;
        }
    }
    return summary;
}

} // namespace mycds::library
