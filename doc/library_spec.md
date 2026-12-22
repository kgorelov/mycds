# MyCDs Library Subsystem — Technical Specification

## 1. Overview & Goals

`mycds` supports browsing, managing, and playing Compact Disc collections stored across **multiple libraries**, spanning local storage (internal drives, removable USB/Thunderbolt HDDs/SSDs, NAS mounts) and remote/cloud storage (S3-compatible object stores or shared digital-asset services).

While physical storage layouts, latency profiles, and underlying I/O primitives differ across backends, **all libraries expose a single, uniform C++20 logical interface (`mycds::library::ILibrary`)** to the playback engine, CLI, and GUI.

### 1.1 Milestone Scope

**In Scope:**
1. **Unified Logical Domain & `ILibrary` C++20 API:** Library descriptors, stable disc identity, disc/track metadata, Red Book sector layout, multi-role artwork & thumbnails, editorial articles, playlists, random-access data streams, and playable `DiscSource` creation.
2. **Fast Incremental Scanning & Local Metadata/Thumbnail Cache:** Two-phase revision discovery (`list -> fetch missing`) backed by `$XDG_CACHE_HOME/mycds/library/<library_id>/` (default `~/.cache/mycds/library/<library_id>/`).
3. **Transactional Write & Staging Protocol:** Optimistic-concurrency staging transactions (`begin -> stage writes -> commit / abort`) suitable for both single-user local drives and multi-user shared remote libraries.
4. **Virtual Stream Integration with `libMirage` & `CueImageSource`:** Bridging `ILibrary` random-access streams into `DiscSource` (`doc/io_abstraction.md` Option A) without temporary full-disc file extraction.
5. **Local Filesystem Library (`LocalLibrary`):** Human-friendly, cross-filesystem-safe on-disk layout with an atomic catalog index and self-healing filesystem rescan.
6. **Disc Import & Enrichment Pipeline:** Importing existing `.cue`/`.toc` + `.bin`/`.img`/`.flac` disc images with automated metadata, artwork, and editorial enrichment.
7. **Mock Library Migration:** Eliminating hardcoded mock arrays in `src/gui/eject_menu_state.cpp` and moving mock albums into a real `ILibrary` mock backend (`MockLibrary` / metadata-only disc fixtures).

**Out of Scope (Deferred to Dedicated Milestones):**
- **Caching disc audio payloads inside `mycds`:** Local storage is fast enough for direct streaming, and remote/cloud backends will implement block caching and read-ahead prefetching inside their own stream transport layer (see `doc/io_abstraction.md`).
- **Physical CD ripping / grabbing:** Audio extraction (`libcdio-paranoia`) will be implemented in a later milestone as a producer feeding the transactional `ILibrary` write API defined here.
- **Cloud / S3 backend implementation:** This milestone designs and validates all remote-friendly contracts (revision sync, virtual streams, atomic commits) and implements `LocalLibrary` and `MockLibrary`.

---

## 2. Architectural Placement

The `library` module sits alongside `source` and `metadata` in `mycds_core`, keeping backend storage details out of `playback` and `gui`:

```mermaid
flowchart TD
    subgraph GUI_CLI["Presentation Layer (src/gui/, src/cli/)"]
        LibScreen["LibraryScreen / CoverWidget / DiskInfoScreen"]
        PlaylistUI["Playlist & Multi-Library Manager"]
        ImporterCLI["Import CLI / GUI Workflow"]
    end

    subgraph LibLayer["Library Layer (src/library/)"]
        Registry["LibraryManager (Multi-Library Registry)"]
        Cache["LibraryMetadataCache (~/.cache/mycds/library/)"]
        ILib["ILibrary (Logical Read + Transactional Write API)"]
        Enrich["Import & Enrichment Pipeline"]
    end

    subgraph Backends["Library Backends"]
        LocalLib["LocalLibrary (POSIX / Removable HDD)"]
        MockLib["MockLibrary (Metadata-Only Fixtures)"]
        FutureCloud["RemoteLibrary (Future S3 / Asset Service)"]
    end

    subgraph Playback["Source & Playback Layer (src/source/, src/playback/)"]
        VStream["ILibraryRandomAccessStream -> MirageStream / CueStream"]
        DSource["DiscSource (TocImageSource / CueImageSource)"]
        Controller["PlaybackController -> PcmRingBuffer -> SDL3"]
    end

    LibScreen --> Registry
    PlaylistUI --> Registry
    ImporterCLI --> Enrich
    Enrich --> ILib
    Registry --> Cache
    Registry --> ILib
    ILib <|.. LocalLib
    ILib <|.. MockLib
    ILib <|.. FutureCloud
    ILib --> VStream
    VStream --> DSource
    DSource --> Controller
```

### Key Architectural Invariants
1. **Zero playback coupling:** `PlaybackController` continues to consume only `mycds::DiscSource` (`readAudioSectors()` producing canonical `2352`-byte `S16LE` sectors). Opening a disc from any library constructs a `DiscSource` backed by the library's random-access stream provider.
2. **Metadata reads never open audio images:** Scanning a library, searching tracks, rendering cover grids, or viewing `DiskInfoScreen` reads only compact metadata manifests and cached thumbnails—never `.bin`, `.img`, `.flac`, or `libMirage` parsers.
3. **Offline resilience for removable drives:** Because metadata and thumbnails are cached under `~/.cache/mycds/library/<library_id>/`, an unmounted external USB HDD can still be browsed in a "disconnected / offline" visual state if desired, and remounting it requires zero full-library re-indexing.

---

## 3. Domain Model & Logical Entities

All library domain types live in namespace `mycds::library` (`src/library/`) and reuse core Red Book types from `src/domain/` (`DiscInfo`, `TrackInfo`, `DiscMetadata`, `TrackMetadata`).

```mermaid
erDiagram
    LIBRARY ||--o{ DISC : contains
    LIBRARY ||--o{ PLAYLIST : contains
    DISC ||--|{ TRACK_ENTRY : has
    DISC ||--o{ DATA_REPRESENTATION : stores
    DISC ||--o{ ARTWORK_ASSET : has
    DISC ||--o{ EDITORIAL_ARTICLE : has
    PLAYLIST ||--o{ PLAYLIST_ITEM : references
    PLAYLIST_ITEM }o--|| DISC : targets
```

### 3.1 Library Identification (`LibraryId` & `LibraryInfo`)

```cpp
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
```

- **Why a stored `libraryId` UUID instead of hashing the mount path?** External USB drives often mount at varying paths across machines or sessions (`/media/user/MyCDs` vs. `/run/media/user/MyCDs`). Storing an immutable `libraryId` inside the library's root `.mycds/library.json` ensures the local cache at `~/.cache/mycds/library/<library_id>/` remains valid regardless of mount path.

### 3.2 Disc Identification (`DiscUid`) & Deduplication

A library **must not** use the 32-bit CDDB Disc ID (`%08x`) or mutable folder names as its primary key:
1. 32-bit CDDB IDs collide across distinct commercial pressings (`doc/cddb_metadata_lookup.md`).
2. Random per-import UUIDs (`UUIDv4`) allow silent duplication—especially when two users concurrently import the same CD into a shared remote library.
3. Using mutable filesystem paths (`Artist/Album`) as IDs breaks playlists and caches whenever a user fixes a typo in an artist or album title.

**Solution — Deterministic `UUIDv5` Identity + `tocSignature` Uniqueness:**

1. **Canonical TOC Signature (`tocSignature`):**
   - Computed deterministically from normalized Red Book sector geometry:
     ```text
     tocSignature = SHA-256("mycds-toc-v1:" + firstTrack + ":" + lastTrack + ":" + endLba
                            + for each track: ":" + number + "," + type + "," + index01Lba)
     ```
   - Unlike 32-bit CDDB IDs, `tocSignature` hashes exact 75-fps sector frame boundaries across all tracks and lead-out. It is invariant across optical drive sample read offsets and across `.toc`/`.bin`, `.cue`/`.img`, and `.cue`/`.flac` rips of the same pressing.
   - *(For `DiscKind::MetadataOnly` mock fixtures lacking real sector LBAs, `tocSignature` hashes canonical synthetic track numbers + durations + performer + title.)*
2. **Deterministic `DiscUid` (`UUIDv5`):**
   - Derived at creation time using a fixed MyCDs namespace UUID (`kMyCdsDiscNamespace`):
     ```text
     discUid = UUIDv5(kMyCdsDiscNamespace, tocSignature + "\0" + normalize_edition(edition))
     ```
     where `normalize_edition(edition)` trims ASCII/UTF-8 whitespace and case-folds (`to_lower_utf8`); for standard imports (`edition == ""`), `discUid` depends solely on `tocSignature`.
   - **Immutability after creation:** Once committed, a disc's `discUid` stored in `disc.json` and `catalog.json` **never changes**, even if the user later edits `title`, `performer`, or `edition` via `writeDiscMeta()`. Playlists and thumbnail caches remain permanently valid.
3. **Two-Layer Deduplication Guarantee:**
   - **Default (`allowDuplicateToc = false`):** A library enforces at most **one** disc per `tocSignature`. Re-importing or re-ripping the same CD (even if the existing disc's metadata or `edition` was later edited) is rejected with `LibraryErrorKind::AlreadyExists` (reporting the existing `discUid`).
   - **Intentional Multi-Edition Override (`allowDuplicateToc = true` with non-empty `edition`):** When a collector explicitly imports a second pressing that shares the exact same TOC (e.g. `edition = "1985 Japan Pressing"` vs. `"2011 Remaster"`), `ILibrary` requires `normalize_edition(edition)` to be non-empty and distinct from every existing disc with that `tocSignature`, producing a distinct deterministic `discUid` while still preventing duplicate imports of that edition.
4. **Secondary Lookup Keys:**
   - Each `DiscRecord` also indexes `cddbDiscId` (`8`-char lowercase hex via `calculate_cddb_disc_id`) and optional `musicBrainzDiscId` / `musicBrainzReleaseId`.

### 3.3 Disc Formats & Audio Data Representations

```cpp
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
    DescriptorFormat descriptor{};
    AudioEncoding encoding{};
    std::string descriptorFilename{};     // Logical name within disc namespace, e.g. "disc.toc"
    std::vector<std::string> dataFiles{}; // Logical companion files, e.g. {"disc.bin"}
    std::uint64_t totalBytes{0};
    bool lossless{true};
};
```

A single logical `Disc` may hold one or more `DiscDataFormat` representations (for example, an archival `toc+bin` image or a space-efficient `cue+flac` image). Currently `DiscKind::Cdda` and `DiscKind::MetadataOnly` are supported; the schema accommodates future optical formats without breaking `DiscRecord`.

### 3.4 Disc Metadata, Track Info, Artwork, and Editorial Info

```cpp
enum class ArtworkRole {
    FrontCover,    // Primary jewel-case front cover (role queried by default in Cover Grid)
    BackInlay,     // Tray card / back tracklist artwork
    Booklet,       // Multi-page booklet scans (ordered by pageIndex 0..K-1)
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
```

Note how `TrackInfo` + `TrackMetadata` satisfy all per-track requirements:
- **Track number & title:** `TrackInfo::number`, `TrackMetadata::title` (plus `performer`, `songwriter`, `isrc`).
- **Track start:** `TrackInfo::index01Lba` (and `startLba` when `INDEX 00` pregap is present), convertible to `MSF` via `src/domain/audio_format.hpp`.
- **Track length:** `track.endLba - track.index01Lba` sectors (`sectors / 75.0` seconds).

### 3.5 Playlists

Playlists are ordered sequences of `(disc, track)` pairs stored inside the library so they travel with external drives and shared remote libraries:

```cpp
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
```

---

## 4. Design Decisions on Challenged Points

`doc/library_idea.md` highlighted three open design questions for challenge and resolution:

### 4.1 Unified Artwork Read / Write API

Rather than proliferating separate methods for front cover vs. other images vs. thumbnails (`readCover`, `readOtherImages`, `readCoverThumb`, `readOtherThumb`, `writeCover`, `writeOther`...), artwork access is unified around `(ArtworkRole, index, ArtworkVariant)` with an `ArtworkFilter`:

- **Inventory without I/O:** `DiscRecord::artworks` already lists every `ArtworkDescriptor` on the disc (`role`, `index`, dimensions, labels).
- **Read only the front cover (fast path):** Calling `readDiscImages(discUid, {.role = ArtworkRole::FrontCover, .variant = ArtworkVariant::ThumbnailSmall, .maxCount = 1})` fetches **only** the first front-cover thumbnail in a single read—ideal for populating the Library Cover Grid.
- **Read specific inlay/booklet slots on demand:** `DiskInfoScreen` steps through `DiscRecord::artworks` and requests `(slot.role, slot.index, ArtworkVariant::ThumbnailMedium)` (or `Original` on zoom) one image at a time.
- **Single write entry point with automatic thumbnailing:** Callers invoke `putDiscImage(tx, discUid, ArtworkWriteRequest)` with the original image bytes and role. The library validates the image header, extracts `width`/`height`, and **automatically generates and stores `ThumbnailSmall` (256 px) and `ThumbnailMedium` (512 px)** inside the transaction staging area before commit.

### 4.2 Structured Metadata vs. Raw `.cue` / `.toc` in `writeDiscMeta`

**Question:** *Should callers write raw `.cue`/`.toc` files directly, or pass a structured C++ metadata model and let the library manage files internally?*

**Decision: Canonical Structured Manifest (`disc.json`) + Preserved Archival Descriptors.**

1. **Why raw `.cue`/`.toc` alone is insufficient as the metadata store:**
   - `.toc` `CD_TEXT` blocks have strict character-set and size limits; `.cue` sheets have non-standard `REM` conventions and cannot store `DiscUid`, multi-source editorial articles, multi-role artwork descriptors, timestamps, or multiple audio format bindings.
   - Parsing thousands of `.toc`/`.cue` files on scan is significantly slower and more error-prone than reading a normalized JSON manifest.
2. **Why original `.toc`/`.cue` descriptors must still be preserved:**
   - Original `.toc` and `.cue` files encode authoritative Red Book framing (`ZERO`/`START` pregaps, sub-index markers, `MOTOROLA` vs. `BINARY` byte order, `DATAFILE` offsets) required by `libMirage` and valued by collectors for archival fidelity.
3. **Resulting Contract:**
   - **During Disc Import (`writeDiscData`):** The caller supplies the original descriptor (`.toc` or `.cue`) alongside its backing audio streams (`.bin`/`.img`/`.flac`), **or** (for a future CD ripper) supplies a `DiscLayout` + raw PCM/FLAC stream from which the library generates a standard `disc.toc` and `disc.cue`.
   - **During Metadata Updates (`writeDiscMeta`):** The caller **always** passes structured C++ domain objects (`DiscMetadataUpdate` containing `DiscMetadata`, `std::vector<TrackMetadata>`, `edition`, and `std::vector<EditorialArticle>`).
   - The library writes `disc.json` authoritatively (and updates the catalog index). On `LocalLibrary`, if a `.cue` descriptor exists, the library also refreshes its non-layout `TITLE`/`PERFORMER`/`REM GENRE`/`REM DATE`/`REM DISCID` lines via `MetadataStore::updateCueContentWithMetadata()` while verifying that `FILE`/`TRACK`/`INDEX`/`PREGAP`/`POSTGAP` directives remain byte-for-byte identical in sector layout.

### 4.3 Local Filesystem Layout Challenge & Refinement

The initial sketch proposed `/Band/Album/{disc.img, disk.flac, disc.cue, disc.toc, cover.jpg}` and `/Playlists/playlist_name.json`. Challenging this against real-world collections exposes four edge cases that the final layout solves:

| Challenge | Failure Mode in Naive `/Band/Album/` | Specification Solution |
| :--- | :--- | :--- |
| **Multiple editions & multi-disc sets** | Two pressings of *Dark Side of the Moon* or *The Wall (Disc 1 & Disc 2)* collide on `/Pink Floyd/The Dark Side of the Moon/`. | Human-readable folder slug `<Artist>/<Year - Album>` with automatic `[<edition>]` or `[<short_uid>]` disambiguation on collision; `discUid` in `disc.json` is authoritative. |
| **Cross-OS external drives (`exFAT` / `NTFS`)** | Album titles like `AC/DC`, `What's Going On?`, `2112: Deluxe`, or trailing dots fail on `exFAT`/`NTFS` USB drives. | Strict UTF-8 filesystem slug sanitizer replacing `/ \ : * ? " < > |` and control chars, trimming trailing `.` and spaces, and capping component byte length to `180` bytes. |
| **Cold scan latency on spinning HDDs / NAS** | Walking 3,000 subdirectories (`stat` + `readdir`) over USB HDD takes seconds on cold OS page cache. | Root `.mycds/catalog.json` stores `catalogRevision` and compact `DiscSummary` + relative directory path for every committed disc (`< 5 ms` single-file read). |
| **Staging isolation & metadata clutter** | Half-written imports or thumbnail files mixed into `/Band/` confuse users and scanners. | Hidden `.mycds/` control directory holds `library.json`, `catalog.json`, `staging/<tx_id>/`, and lockfile; thumbnails live in `<album_dir>/.thumbs/`. |

#### Final Local Library Directory Layout

```text
<library_root>/
├── .mycds/
│   ├── library.json                 # LibraryId (UUID), schemaVersion, displayName, createdAt
│   ├── catalog.json                 # Atomic committed index: catalogRevision, discUid -> path + DiscSummary, playlists
│   ├── lock                         # Advisory lockfile used only during commit / rescan
│   └── staging/
│       └── <tx_id>/                 # Isolated per-transaction staging workspace
│           ├── tx.json              # Base revision, staged operations log, lease timestamp
│           └── discs/<disc_uid>/...
├── Playlists/
│   └── <slug>__<short_id>.json      # Canonical Playlist JSON (human-recognizable filename)
└── <Sanitized Artist>/
    └── <YYYY - Sanitized Album>[ (<Edition>)]/
        ├── disc.json                # Canonical DiscRecord manifest (UUID, DiscInfo, TrackInfo[], meta, editorial)
        ├── disc.toc                 # Preserved or generated TOC descriptor (optional if .cue present)
        ├── disc.cue                 # Preserved or generated CUE descriptor (optional if .toc present)
        ├── disc.bin                 # Raw CD-DA image (or disc.img / disc.flac / per-track .flac)
        ├── cover.jpg                # FrontCover original (role-named: back.jpg, disc_art.jpg, booklet_01.jpg...)
        └── .thumbs/
            ├── cover_256.jpg        # Pre-generated ThumbnailSmall
            └── cover_512.jpg        # Pre-generated ThumbnailMedium
```

---

## 5. `ILibrary` C++20 Interface Specification

### 5.1 Error Model

```cpp
enum class LibraryErrorKind {
    NotFound,             // DiscUid, PlaylistId, Artwork, or Stream file does not exist
    AlreadyExists,        // Duplicate disc (matching DiscUid or tocSignature) rejected
    Offline,              // Removable drive unmounted or remote endpoint unreachable
    ReadOnly,             // Write transaction attempted on a read-only library
    InvalidArgument,      // Malformed metadata, unsupported image format, out-of-bounds offset
    CorruptData,          // Checksum mismatch, truncated audio backing file, invalid JSON manifest
    TransactionConflict,  // Optimistic concurrency conflict against concurrent commit
    TransactionClosed,    // Operation on already committed or aborted transaction
    IoError               // Underlying filesystem or network transport failure
};

class LibraryError : public std::runtime_error {
public:
    LibraryError(
        LibraryErrorKind kind,
        std::string message,
        std::string conflictingEntityId = {});

    [[nodiscard]] LibraryErrorKind kind() const noexcept;

    /// Populated on AlreadyExists / TransactionConflict (e.g. existing DiscUid in catalog).
    [[nodiscard]] const std::string& conflictingEntityId() const noexcept;
};
```

### 5.2 Virtual Random-Access Stream (`ILibraryRandomAccessStream`)

Designed directly to satisfy `libMirage` `MirageStream` and `CueImageSource` requirements from `doc/io_abstraction.md`:

```cpp
class ILibraryRandomAccessStream {
public:
    virtual ~ILibraryRandomAccessStream() = default;

    /// Logical identifier / filename (used by libMirage get_filename() and extension probing).
    [[nodiscard]] virtual std::string logicalName() const = 0;

    /// Exact byte size in O(1) without streaming to EOF.
    [[nodiscard]] virtual std::uint64_t size() const noexcept = 0;

    /// Stateless positional read: reads up to destination.size() bytes starting at byteOffset.
    /// Returns 0 at EOF; throws LibraryError(IoError / Offline) on read failure.
    /// Thread-safe for concurrent non-mutating reads.
    virtual std::size_t readAt(
        std::uint64_t byteOffset,
        std::span<std::byte> destination) = 0;
};
```

- Because `readAt(byteOffset, destination)` is **stateless with respect to a cursor**, multiple `MirageStream` wrappers (each maintaining its own `uint64_t cursor_` for `seek`/`tell`/`read`) or `CueImageSource` sector reads can share or wrap a single stream safely without mutex contention or `std::ifstream` open/close churn.

### 5.3 Core `ILibrary` Read & Transactional Write Interface

```cpp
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

class ILibrary {
public:
    virtual ~ILibrary() = default;

    // --- Library Identity & Health ---
    [[nodiscard]] virtual LibraryInfo getLibraryInfo() const = 0;

    // --- Fast Discovery & Metadata Reads ---
    /// Lightweight O(1) revision listing for cache synchronization.
    virtual std::pair<std::uint64_t, std::vector<DiscRevisionEntry>> listDiscRevisions() const = 0;

    /// Lists compact summaries for all committed discs in the library.
    virtual std::vector<DiscSummary> listDiscs() const = 0;

    /// Returns any committed discs matching the given canonical tocSignature (fast O(1) index lookup).
    virtual std::vector<DiscSummary> findDiscsByToc(std::string_view tocSignature) const = 0;

    /// Fetches full DiscRecord (layout, track list, CDDB metadata, artwork inventory, articles).
    virtual DiscRecord readDiscMeta(std::string_view discUid) const = 0;

    /// Batch metadata fetch for missing/stale discs during incremental cache sync.
    virtual std::vector<DiscRecord> readDiscMetaBatch(
        std::span<const std::string> discUids) const = 0;

    // --- Unified Artwork & Thumbnail Reads ---
    /// Unified image reader. To read only the primary front cover thumbnail:
    ///   readDiscImages(uid, {.role = ArtworkRole::FrontCover,
    ///                        .variant = ArtworkVariant::ThumbnailSmall,
    ///                        .maxCount = 1});
    virtual std::vector<ArtworkPayload> readDiscImages(
        std::string_view discUid,
        const ArtworkQuery& query = {}) const = 0;

    // --- Disc Data & Playback Integration ---
    /// Opens a byte-level random-access stream to a disc's descriptor or audio file
    /// (supports reading from any offset; backs MirageStream and CueImageSource).
    virtual std::shared_ptr<ILibraryRandomAccessStream> openDiscFileStream(
        std::string_view discUid,
        std::string_view logicalFilename) const = 0;

    /// Opens a playable mycds::DiscSource for the specified disc (optionally selecting formatId).
    /// Throws LibraryError(InvalidArgument) if disc.kind == DiscKind::MetadataOnly.
    virtual std::unique_ptr<mycds::DiscSource> openDiscSource(
        std::string_view discUid,
        std::string_view preferredFormatId = {}) const = 0;

    // --- Playlists (Read) ---
    virtual std::vector<PlaylistSummary> listPlaylists() const = 0;
    virtual Playlist readPlaylist(std::string_view playlistId) const = 0;

    // --- Transactional Staging & Mutation ---
    virtual TransactionId beginTransaction() = 0;

    /// Computes deterministic UUIDv5 DiscUid, performs fast pre-flight duplicate check against
    /// the catalog (throwing LibraryError(AlreadyExists, existingUid) before audio data upload),
    /// and initializes the disc in the staging area.
    virtual std::string createDisc(
        const TransactionId& tx,
        const DiscCreateParams& params) = 0;

    /// Streams or writes a disc descriptor/audio backing file into staging and registers DiscDataFormat.
    virtual void writeDiscDataFile(
        const TransactionId& tx,
        std::string_view discUid,
        std::string_view logicalFilename,
        ILibraryRandomAccessStream& sourceStream) = 0;

    virtual void registerDiscDataFormat(
        const TransactionId& tx,
        std::string_view discUid,
        const DiscDataFormat& format) = 0;

    /// Updates structured disc/track metadata and editorial articles in staging.
    virtual void writeDiscMeta(
        const TransactionId& tx,
        std::string_view discUid,
        const DiscMetadataUpdate& metadata) = 0;

    /// Unified image writer: stages original image and auto-generates ThumbnailSmall & ThumbnailMedium.
    virtual ArtworkDescriptor putDiscImage(
        const TransactionId& tx,
        std::string_view discUid,
        const ArtworkWriteRequest& request) = 0;

    virtual void removeDiscImage(
        const TransactionId& tx,
        std::string_view discUid,
        ArtworkRole role,
        std::uint32_t index) = 0;

    virtual void deleteDisc(
        const TransactionId& tx,
        std::string_view discUid) = 0;

    /// Creates or updates a playlist in staging (if playlist.summary.playlistId is empty, assigns a new UUID).
    virtual std::string putPlaylist(
        const TransactionId& tx,
        const Playlist& playlist) = 0;

    virtual void deletePlaylist(
        const TransactionId& tx,
        std::string_view playlistId) = 0;

    /// Validates staged entities, checks optimistic concurrency, atomically publishes changes,
    /// and increments catalogRevision. Returns the new catalogRevision.
    virtual std::uint64_t commitTransaction(const TransactionId& tx) = 0;

    /// Discards all staged files for tx without affecting committed state.
    virtual void abortTransaction(const TransactionId& tx) noexcept = 0;
};
```

---

## 6. `libMirage` & `DiscSource` Integration

As analyzed in `doc/io_abstraction.md`, `PlaybackController` interacts strictly with `DiscSource::readAudioSectors(startLba, sectorCount)`. Integrating `ILibrary` with `libMirage` and `CueImageSource` proceeds cleanly via **Option A (Virtual Stream Hook)**:

1. **`MirageLibraryStream` (`src/source/mirage_library_stream.hpp/.cpp`):**
   - A lightweight `GObject` implementing `MirageStreamInterface` (`mirage/stream.h`) around `std::shared_ptr<ILibraryRandomAccessStream>` + `std::uint64_t cursor_`.
   - `read()` delegates to `stream_->readAt(cursor_, buf)` and advances `cursor_`.
   - `seek(..., G_SEEK_END)` resolves instantaneously in $O(1)$ using `stream_->size()` without reading to EOF.
   - `get_filename()` returns `stream_->logicalName()` so `libMirage` parser and filter probes (`filter-sndfile` for FLAC/WAV, `image-toc`, `image-cue`) match extensions and magic bytes transparently.
2. **`MirageContext` Stream-Factory Callback (`external/cdemu/libmirage/mirage/context.c` & `utils.c`):**
   - Add an optional `MirageStreamOpenFunc` callback + user-data pointer on `MirageContext`.
   - When registered, `mirage_context_create_input_stream()` and companion-file lookup (`mirage_helper_find_data_file()`) resolve filenames (e.g. `disc.bin` or `disc.flac` referenced inside `disc.toc`) through a library-scoped opener lambda:
     ```cpp
     [library, discUid](std::string_view filename) {
         return library->openDiscFileStream(discUid, filename);
     }
     ```
   - When unregistered (standalone local file playback via CLI or `ImageFileScreen`), `libMirage` falls back to its unmodified `MirageFileStream` behavior.
3. **`CueImageSource` Stream Refactor (`src/source/cue_image_source.cpp`):**
   - Replace per-chunk `std::ifstream` opening in `CueImageSource::readAudioSectors()` with persistent `std::shared_ptr<ILibraryRandomAccessStream>` handles (providing a `LocalFileRandomAccessStream` implementation using `pread()` on POSIX for standalone `.cue` files—which also eliminates file-open overhead during normal local `.cue` playback).
4. **Open-Time Truncation Check Optimization:**
   - When backed by `ILibraryRandomAccessStream`, `TocImageSource` and `CueImageSource` verify backing file completeness using `stream->size()` rather than reading the final sector at EOF, avoiding tail-probe latency spikes on remote streams (`doc/io_abstraction.md` Section 3.2).

---

## 7. Caching & Fast Incremental Sync

### 7.1 Local Cache Directory Layout

Following XDG Base Directory conventions (`$XDG_CACHE_HOME/mycds/library/<library_id>/`, defaulting to `~/.cache/mycds/library/<library_id>/`):

```text
~/.cache/mycds/library/<library_id>/
├── library_meta.json            # Cached LibraryInfo (displayName, lastKnownRevision, lastSyncedAt)
├── catalog_cache.json           # Compact array/map of all cached DiscRecord entries + PlaylistSummary[]
└── thumbs/
    └── <disc_uid>/
        ├── front_0_256.jpg      # Cached ThumbnailSmall for zero-latency Cover Grid startup
        └── <role>_<idx>_512.jpg # Lazily cached ThumbnailMedium for DiskInfo / CoverWidget
```

*(Disc audio data is **never** written into `~/.cache/mycds/library/`.)*

### 7.2 Two-Phase Incremental Sync Protocol

Designed so cold UI startup is instantaneous and remote libraries minimize network round-trips:

```mermaid
sequenceDiagram
    participant UI as LibraryScreen / GUI
    participant Cache as LibraryMetadataCache
    participant Lib as ILibrary (Local or Remote)

    UI->>Cache: loadCachedSnapshot(libraryId)
    Cache-->>UI: Immediate cached DiscRecords + local thumb paths (< 10 ms)

    UI->>Lib: async listDiscRevisions()
    Lib-->>Cache: (remoteCatalogRev, [{discUid, metaRev, artRev}, ...])

    alt remoteCatalogRev == cachedCatalogRev
        Cache-->>UI: Up-to-date (0 disc reads)
    else Revisions differ
        Cache->>Cache: Compute added/updated discUids & pruned deleted discUids
        Cache->>Lib: readDiscMetaBatch(missingOrStaleUids) (chunked, e.g. 50/batch)
        Lib-->>Cache: Updated DiscRecord[]
        Cache->>Cache: Atomic write catalog_cache.json.tmp -> rename()
        Cache-->>UI: Publish updated catalog snapshot
    end
```

1. **Instant Cold Start:** On launch, `LibraryMetadataCache` loads `catalog_cache.json` immediately on a background worker and populates `LibraryScreen` before querying remote or external storage.
2. **Delta-Only Metadata Fetch:** Even for a 5,000-disc remote S3 library where 3 new albums were added by another user, `listDiscRevisions()` downloads a single compact index, detects the 3 missing `discUid`s, and calls `readDiscMetaBatch()` for only those 3 discs.
3. **On-Demand Thumbnail Caching:** Cover Grid tiles check `~/.cache/mycds/library/<library_id>/thumbs/<disc_uid>/front_0_256.jpg` first; cache misses queue an asynchronous `readDiscImages(..., ThumbnailSmall, maxCount = 1)` fetch, persist the file atomically to `thumbs/`, and upload the decoded RGBA pixels to an OpenGL texture on the render thread.

---

## 8. Transactional Staging & Commit Protocol

Because remote libraries may be shared concurrently by multiple users (and local imports can fail mid-copy due to disk-full or power loss), **every library mutation is transactional**.

```mermaid
stateDiagram-v2
    [*] --> ActiveStaging : beginTransaction()
    ActiveStaging --> ActiveStaging : createDisc / writeDiscDataFile / writeDiscMeta / putDiscImage / putPlaylist
    ActiveStaging --> DuplicateRejected : createDisc() pre-flight hits existing DiscUid / tocSignature
    ActiveStaging --> Validating : commitTransaction(tx)
    ActiveStaging --> Aborted : abortTransaction(tx)
    Validating --> ConflictCheck : Checksums & layout valid
    Validating --> ActiveStaging : Validation error (caller may fix or abort)
    ConflictCheck --> Publishing : No conflicting DiscUid / tocSignature / playlistId
    ConflictCheck --> ConflictFailed : Concurrent duplicate DiscUid/TOC or conflicting edit
    Publishing --> Committed : Atomic catalog.json swap
    DuplicateRejected --> Aborted : Caller aborts or switches to update
    Aborted --> [*] : Staging dir purged
    ConflictFailed --> [*] : Staging dir purged
    Committed --> [*]
```

### 8.1 Staging Mechanics & Concurrent Deduplication

1. **`beginTransaction()`:**
   - Records `baseCatalogRevision = currentCatalogRevision`.
   - Creates `<root>/.mycds/staging/<tx_uuid>/tx.json` recording `txId`, `baseCatalogRevision`, `createdAt`, and an operation log (`CreateDisc`, `UpdateDisc`, `DeleteDisc`, `UpsertPlaylist`, `DeletePlaylist`).
2. **Pre-Flight Deduplication in `createDisc(tx, params)`:**
   - Computes `tocSignature` from `(params.discInfo, params.tracks)` and deterministic `discUid = compute_disc_uid(tocSignature, params.metadata.edition)`.
   - Checks the catalog snapshot immediately—**before** ripping a physical CD or copying/uploading hundreds of megabytes of audio:
     - If `discUid` already exists in the catalog, throws `LibraryError(AlreadyExists, ..., existingDiscUid)`.
     - If `!params.allowDuplicateToc` and *any* committed disc already has `tocSignature`, throws `LibraryError(AlreadyExists, ..., existingDiscUid)`.
     - If `params.allowDuplicateToc`, verifies `normalize_edition(params.metadata.edition)` is non-empty and differs from every committed disc sharing `tocSignature`; otherwise throws `LibraryError(AlreadyExists)` (or `InvalidArgument` if `edition` is empty).
3. **Staging Writes:**
   - New or modified disc files are written exclusively inside `.mycds/staging/<tx_uuid>/discs/<disc_uid>/`.
   - Because staging paths are namespaced by `<tx_uuid>`, two users concurrently importing the same CD on a shared remote library never overwrite each other's in-flight staging files even though both compute the identical `discUid`.
   - Committed discs remain untouched while staging is in progress; concurrent readers see a consistent snapshot at `baseCatalogRevision`.
   - `putDiscImage()` decodes the uploaded image (JPEG/PNG/WebP), validates dimensions, generates `256px` and `512px` thumbnails, computes SHA-256, and writes all variants into the staging disc folder.
4. **`commitTransaction(tx)`:**
   - **Completeness Validation:**
     - For `DiscKind::Cdda`, verifies at least one `DiscDataFormat` is registered, all referenced descriptor and audio files exist in staging (or already exist in the committed disc for metadata-only edits), and opening the staged `DiscSource` succeeds with matching `DiscInfo::endLba` and track count.
     - For `DiscKind::MetadataOnly`, verifies `discInfo`, `tracks`, and `discMetadata` invariants without requiring audio files.
   - **Concurrency, Deduplication & Rebase Rule (Optimistic Concurrency Control):**
     - Acquires commit lock (`.mycds/lock` `flock` on `LocalLibrary`; conditional `If-Match: <etag>` CAS loop on future S3 `RemoteLibrary`).
     - Re-reads the latest committed `catalog.json`.
     - **Atomic Commit-Time Deduplication (2-User Concurrent Import Race):**
       - For every `CreateDisc` operation in `tx`, re-evaluates the uniqueness rules against the latest `catalog.json`:
         - `discUid` must not exist in `catalog.json`.
         - If `!allowDuplicateToc`, `tocSignature` must not exist in `catalog.json`.
         - If `allowDuplicateToc`, `(tocSignature, normalize_edition(edition))` must not exist in `catalog.json`.
       - Therefore, if User A and User B concurrently start importing the same CD at `catalogRevision = N`, both compute the **same deterministic `discUid`** and stage in their separate `<tx_A>` / `<tx_B>` workspaces. User A commits `N + 1` first; when User B calls `commitTransaction(tx_B)`, this check sees `discUid` / `tocSignature` now present in `N + 1`, aborts and cleans up `.mycds/staging/<tx_B>/`, and throws `LibraryError(AlreadyExists, ..., existingDiscUid)`—guaranteeing **zero duplicate discs**.
     - **Update Conflict vs. Auto-Merge:**
       - If `latestRevision != tx.baseCatalogRevision` and all `CreateDisc` uniqueness checks pass:
         - **Disjoint changes auto-merge:** If concurrent commits added/modified *different* `discUid`s (with non-conflicting `tocSignature`s) and `playlistId`s than `tx`, `tx` rebases cleanly onto `latestRevision + 1`.
         - **Overlapping edits conflict:** If any existing `discUid` or `playlistId` updated/deleted by `tx` has a newer `metaRevision`/`artworkRevision`/`revision` than `tx` observed at `baseCatalogRevision`, `commitTransaction()` throws `LibraryError(TransactionConflict, ..., entityId)` without clobbering concurrent work.
   - **Atomic Publish (`LocalLibrary`):**
     - `fsync()` staged files, atomically move/swap staged disc directories into `<Artist>/<Album>/` (using a temporary backup path for updates so rollback on I/O error is lossless), write `.mycds/catalog.json.tmp`, `fsync()`, and `rename(".mycds/catalog.json.tmp", ".mycds/catalog.json")`.
     - Remove `.mycds/staging/<tx_uuid>/` and update `LibraryMetadataCache`.
5. **Orphan Transaction Garbage Collection:**
   - Transactions inactive for longer than a configurable lease TTL (default `24 hours`) are automatically cleaned up on library open or maintenance sweep.

---

## 9. Disc Import & Enrichment Pipeline

### 9.1 Supported Import Sources
1. **Existing Disc Image Import (Implemented in this Milestone):**
   - Accepts a path to `.cue` or `.toc` (resolving companion `.bin`, `.img`, `.flac`, `.wav` files).
   - Auto-discovers adjacent local assets in the source directory:
     - Existing MyCDs metadata sidecar (`<stem>.mycds.json` or `~/.cache/mycds/cddb/<discid>.json`).
     - Conventional artwork filenames (`cover.{jpg,jpeg,png,webp}`, `folder.*`, `front.*`, `back.*`, `inlay.*`, `disc.*`, `cd.*`, `booklet*.*`, `scans/*`).
2. **Physical Optical Disc Rip (Future Milestone):**
   - Will extract accurate audio + TOC/CUE from `/dev/sr0` and feed the exact same enrichment + `ILibrary` transaction pipeline.

### 9.2 Enrichment Stages (`DiscEnrichmentPipeline`)

During import, `DiscEnrichmentPipeline` enriches the disc through ordered, fault-tolerant providers (offline or failed lookups never block importing the disc):

```mermaid
flowchart LR
    Parse["1. Parse Image\n(ImageSource -> DiscInfo,\nTrackInfo[], CD-TEXT/CUE,\nCDDB DiscId)"]
    Local["2. Local Sidecar &\nFolder Artwork Scan\n(cover.jpg, back.jpg,\nbooklet*.jpg)"]
    MetaDB["3. Track/Album Metadata\n(GnuDB CDDB + MusicBrainz\nTOC Lookup)"]
    ArtDB["4. Remote Artwork\n(Cover Art Archive:\nFront, Back, Booklet, Medium)"]
    Editorial["5. Editorial Info\n(Wikipedia REST Summary\n+ Release Liner Notes)"]
    Review["6. Optional User Review /\nCLI Confirmation ->\nTransactional Commit"]

    Parse --> Local --> MetaDB --> ArtDB --> Editorial --> Review
```

| Stage | Provider / Mechanism | Populated `DiscRecord` Fields |
| :--- | :--- | :--- |
| **1. Layout & Embedded Meta** | `TocImageSource` / `CueImageSource` + `calculate_cddb_disc_id` | `discInfo`, `tracks`, initial `discMetadata` / `trackMetadata` (from CD-TEXT / CUE), `cddbDiscId`, `tocSignature` |
| **2. Local Companion Assets** | Directory scanner + `MetadataStore` | Preserves user-curated sidecar metadata and local high-res scans (`FrontCover`, `BackInlay`, `Booklet`, `DiscArt`) |
| **3. Online Metadata** | Existing `CddbProvider` (GnuDB) + `MusicBrainzProvider` (DiscID TOC web service) | Authoritative `title`, `performer`, `releaseYear`, `genre`, `catalog`, per-track `title`/`isrc`, MusicBrainz Release MBID |
| **4. Online Artwork** | Cover Art Archive (`coverartarchive.org/release/<mbid>`) when local artwork is missing | Downloads available `Front`, `Back`, `Medium` (`DiscArt`), and `Booklet` images |
| **5. Editorial & Disc Info** | Wikipedia MediaWiki REST summary API (via MusicBrainz Wikidata/Wikipedia relation or `Artist + Album` search) + release notes | Populates `editorialArticles` (`"Wikipedia"`, `"Release Notes"`), replacing the hardcoded text previously in `DiskInfoState` |

- **Duplicate Prevention on Import:**
  1. Immediately after Stage 1 parses the image layout (`tocSignature`), the importer queries `library->findDiscsByToc(tocSignature)` (and `createDisc()` enforces the same check atomically).
  2. By default, re-importing an existing CD stops immediately with `LibraryErrorKind::AlreadyExists` before any audio copying or online lookups occur; in the GUI/CLI, the user can choose to **Skip / Open Existing**, **Update Metadata/Artwork** on the existing `discUid`, or explicitly import a separate pressing (`allowDuplicateToc = true` with a required `edition` label such as `"1985 Japan Pressing"`).
  3. If a concurrent user commits the same CD while an import is in progress, `commitTransaction()` catches the duplicate atomically (`AlreadyExists`), purges the staged files, and surfaces the newly committed disc to the user.

---

## 10. GUI & CLI Integration

1. **Multi-Library Configuration (`~/.config/mycds/settings.json`):**
   - Persist a list of registered libraries (`libraries: [{libraryId, path, displayName, enabled}]`) and `activeLibraryId`.
   - `SettingsScreen` gains a **Libraries** section to add/remove local library folders and trigger manual rescan.
2. **`LibraryScreen` (`src/gui/screens/library_screen.cpp`):**
   - Add a library selector dropdown when more than one library is configured (with an `"All Libraries"` aggregated view option).
   - Bind `LibraryCatalogState` to `LibraryMetadataCache` snapshots instead of hardcoded `create_mock_library_entries()`.
   - Render real cached `ThumbnailSmall` (`256x256`) OpenGL textures inside the jewel-case frame in **Covers** view, falling back gracefully to `DrawJewelCasePlaceholder()` only when `hasFrontCover == false` or while a thumbnail texture is streaming in.
   - Clicking **Load Album** (or pressing `Enter` / double-clicking) calls `CdDisplayModel::open_library_disc_async(libraryId, discUid)` for `DiscKind::Cdda` discs (or loads metadata-only preview state for `DiscKind::MetadataOnly` mock discs).
3. **`CdCoverWidget` & `DiskInfoScreen`:**
   - `CdCoverWidget` displays the active disc's `FrontCover` (`ThumbnailMedium` / `512x512`).
   - `DiskInfoScreen` populates its artwork carousel dynamically from `DiscRecord::artworks` (`FrontCover`, `BackInlay`, `Booklet` pages, `DiscArt`) and renders `DiscRecord::editorialArticles` in the **Album Info** tab.
4. **CLI (`cdplayer` / `mycds`):**
   - Subcommands / flags for headless testing and batch management:
     - `library init <path> [--name <name>]`
     - `library list [--library <path_or_id>]`
     - `library import <cue_or_toc_path> --library <path_or_id> [--edition <label>] [--enrich / --no-enrich]`
     - `library rescan --library <path_or_id>`

---

## 11. Implementation Phases

### Phase 1 — Core Library Domain, `ILibrary` API & Local Cache
- Define `src/library/` domain headers (`library_types.hpp`, `library.hpp`, `library_error.hpp`, `random_access_stream.hpp`, `disc_identity.hpp` for `tocSignature` and deterministic `UUIDv5` `DiscUid`).
- Implement `LibraryMetadataCache` (`~/.cache/mycds/library/<library_id>/`) with two-phase revision diffing and atomic JSON persistence.
- Unit tests covering deterministic `DiscUid` equivalence across `.toc`/`.cue` sources, revision diffing, cold-cache load, incremental delta sync, deletion pruning, and offline fallback.

### Phase 2 — `MockLibrary` & Removal of Hardcoded GUI Mocks
- Implement `MockLibrary` (`ILibrary` implementation storing `DiscKind::MetadataOnly` discs, playlists, procedural/test cover images, and editorial articles in memory or JSON fixtures, with full transaction semantics).
- Migrate the 7 hardcoded albums in `create_mock_library_entries()` and hardcoded Wikipedia/Magazine/Liner Notes strings in `DiskInfoState` (`src/gui/eject_menu_state.cpp`) into `MockLibrary` fixtures.
- Wire `LibraryScreen` and `DiskInfoScreen` to query `ILibrary` / `LibraryMetadataCache` and delete the legacy mock arrays from production GUI state.

### Phase 3 — Virtual Stream Bridge (`libMirage` & `CueImageSource`)
- Implement `LocalFileRandomAccessStream` (POSIX `pread`) and `MirageLibraryStream` (`GObject` `MirageStreamInterface`).
- Add optional stream-factory & companion-file-resolver hooks to `MirageContext` (`external/cdemu/libmirage`) and refactor `CueImageSource` to read via `ILibraryRandomAccessStream`.
- Integration tests verifying sector-identical PCM output (`TocImageSource` and `CueImageSource`, including `.bin` and `.flac` via `filter-sndfile`) when streaming through `ILibraryRandomAccessStream` vs. direct filesystem paths.

### Phase 4 — `LocalLibrary` Backend, Artwork Decoding/Thumbnails & GUI Textures
- Implement `LocalLibrary` with `.mycds/library.json`, `.mycds/catalog.json`, UTF-8 cross-filesystem path sanitization, transactional `.mycds/staging/<tx_id>/`, optimistic concurrency checks, atomic `rename()` commits, and self-healing `rescan()`.
- Integrate lightweight image decoding/resizing (`stb_image` / `stb_image_resize2` / `stb_image_write`) for automatic `256px` / `512px` thumbnail generation and OpenGL texture loading in `LibraryScreen`, `CdCoverWidget`, and `DiskInfoScreen`.
- Unit and crash-safety tests covering single-user double-import rejection (`AlreadyExists`), two-transaction concurrent duplicate-import race rejection, intentional multi-edition override (`allowDuplicateToc` + `edition`), conflict detection on concurrent edits, rollback on corrupt/truncated data, and directory name collision handling.

### Phase 5 — Disc Import & Enrichment Pipeline
- Implement `DiscImporter` (importing `.cue`/`.toc` + `.bin`/`.img`/`.flac` + companion local scans + `.mycds.json` sidecars into a `LocalLibrary` transaction).
- Implement `DiscEnrichmentPipeline` integrating `CddbProvider`, `MusicBrainzProvider`, Cover Art Archive artwork fetching, and Wikipedia REST editorial fetching (with mockable HTTP transport interfaces for deterministic offline unit tests).
- Expose import workflow in both CLI and GUI (`ImageFileScreen` / `LibraryScreen` `"Import to Library..."` action).

### Phase 6 — Library Playlists & Multi-Library Settings
- Implement `Playlist` CRUD in `LocalLibrary` (`Playlists/*.json`) and wire cross-disc `(discUid, trackNumber)` queue playback into `CdDisplayModel` / `cd_playlist_widget.cpp`.
- Add multi-library management in `SettingsScreen` (`settings.json`), library switcher in `LibraryScreen`, and graceful online/offline detection for removable external drives.
