# I/O Abstraction & Remote CD Library Integration Analysis

## Overview

`mycds` plans to support both local and remote CD libraries (backed by S3 or a digital-asset library providing a file-like API with caching and prefetching).

Integrating a file-like virtual I/O layer into `mycds` and `libMirage` is **low-to-moderate effort**. Both `mycds` and `libMirage` already isolate sector reading behind clean abstractions, though `libMirage` does not expose a public C API for custom stream injection out of the box and has two internal places that touch the local OS filesystem directly. Because `libMirage` is built in-tree (`external/cdemu/libmirage` in `CMakeLists.txt`), adding a virtual I/O hook is straightforward.

---

## 1. How `libMirage` Handles File I/O

### What Already Works Through `MirageStream`

Once a file is opened, **100% of `libMirage`'s image parsers, `MirageFragment` sector reads, and `MirageFilterStream` plugins** (including `filter-sndfile` for FLAC/WAV, `filter-gzip`, `filter-xz`, `filter-ecm`, etc.) operate strictly through the `MirageStream` GObject interface (`mirage/stream.h`):

- `read(buffer, count, error)`
- `seek(offset, G_SEEK_SET | G_SEEK_CUR | G_SEEK_END, error)`
- `tell()`
- `get_filename()`
- `is_writable()` / `write()` / `move_file()` (unused for read-only playback)

None of the image parsers or decompression/audio filters call POSIX `open()` or `fopen()` directly for sector I/O.

### The Two Local-Filesystem Bottlenecks in `libMirage`

1. **Hardcoded `MirageFileStream` instantiation (`mirage/context.c` & `mirage/file-stream.c`):**
   - `mirage_context_create_input_stream()` always creates a `MirageFileStream` (`mirage_file_stream_open()`), which calls GIO's `g_file_new_for_path()`, `g_file_query_file_type()`, and `g_file_read()`.
2. **Local directory lookup for companion data files (`mirage/utils.c`):**
   - Multi-file parsers (`images/image-toc/parser.c`, `images/image-cue/parser.c`, `images/image-ccd/parser.c`, etc.) call `mirage_helper_find_data_file()` to resolve relative `.bin` / `.flac` / `.wav` filenames referenced inside descriptor files.
   - `mirage_helper_find_data_file()` calls `g_file_test(..., G_FILE_TEST_IS_REGULAR)` and `g_dir_open()` directly against the local filesystem.

*(Note: Multi-part split container filters such as `filter-dmg` and `filter-isz` also instantiate `MirageFileStream` directly for secondary `.dmgpart` / `.i01` segments, though these formats are not used for Red Book CD audio libraries.)*

---

## 2. Options for Bridging a File-Like API into `libMirage`

### Option A: Add a VFS / Stream-Factory Hook to `MirageContext` (Recommended)

1. Implement a custom GObject class (~100 lines of C/C++) implementing `MirageStreamInterface` (`mirage/stream.h`) that delegates `read`, `seek`, `tell`, and `get_filename` to the library's file-like C++ API.
2. Add an optional stream-factory and companion-file-resolver callback to `MirageContext`:
   - In `mirage_context_create_input_stream()` (`mirage/context.c`), use the custom callback (when registered) to create the base `MirageStream` instead of `MirageFileStream`.
   - Provide a context-aware data-file resolution path (falling back to `mirage_helper_find_data_file()` when no custom resolver is set) so `.toc` and `.cue` parsers resolve companion `.bin`/`.flac` files via the library API.

**Why this works cleanly:** `mirage_context_create_input_stream()` constructs the `MirageFilterStream` chain *on top of* whatever base `MirageStream` is opened (`mirage/context.c`). Every `libMirage` image parser and compressed audio filter (including FLAC/WAV via `filter-sndfile`) will automatically work over remote streams without further changes.

### Option B: Keep `libMirage` Unmodified

- **FUSE / Local Cache Mount:** If the digital-asset library exposes a local FUSE mount or stages files to a local cache directory, `libMirage` works with zero modifications.
- **Custom C++ Parsers Without `libMirage`:** Currently, `mycds` only uses `libMirage` for `.toc` images (`src/source/image_source.cpp`, `src/source/toc_image_source.cpp`), while `.cue` images already use a native C++ parser (`src/source/cue_parser.cpp`, `src/source/cue_image_source.cpp`). However, keeping `libMirage` via Option A avoids reimplementing `.toc` parsing, CD-TEXT decoding, and FLAC/compressed audio filter support.

---

## 3. Requirements on the Remote File-Like API

To ensure fast disc loading and glitch-free playback without wasteful downloads, the file-like wrapper should satisfy the following access patterns:

1. **O(1) `SEEK_END` / File-Size Queries:**
   - When opening a stream, `mirage_context_create_input_stream()` probes every registered `MirageFilterStream` plugin. Several filters (including `filter-sndfile`) read magic bytes at offset `0` and seek to `G_SEEK_END` + `tell()` to determine stream length. Seeking to `END` must use known object metadata (e.g., S3 `HEAD` / library manifest size) rather than streaming to EOF.
2. **Graceful Handling of Open-Time Tail Probes:**
   - During `TocImageSource` construction (`src/source/toc_image_source.cpp`), `mycds` reads the **final sector** (`frag_len - 1`) of each audio fragment to detect truncated image files early.
   - Prefetchers in the file-like layer should treat single-sector tail reads (or filter-probe seeks) as random probes rather than discarding head buffers or triggering large read-ahead fetches at EOF. (Alternatively, `TocImageSource` can validate stream byte length directly against expected fragment size when backed by a library stream.)
3. **In-Memory Block Caching for Small Sequential Reads:**
   - During playback, `TocImageSource::readAudioSectors()` loops sector-by-sector, calling `mirage_fragment_read_main_data_fast()` for `2352` bytes at a time (`16` sectors per worker chunk by default).
   - As long as the file-like wrapper buffers blocks in memory (e.g., 256 KB–4 MB chunks with read-ahead), those 2352-byte calls hit local RAM instead of issuing per-sector network requests.

---

## 4. `mycds` Player Integration Points

The core playback pipeline in `mycds` is already decoupled from file paths:
- `PlaybackController` (`src/playback/playback_controller.cpp`) interacts solely with `DiscSource::readAudioSectors()` on a dedicated background producer thread and pushes canonical S16LE PCM into a lock-free `PcmRingBuffer`. The real-time SDL3 audio callback never blocks on source I/O.

Targeted changes needed in `mycds`:

1. **Inject Virtual File Handles into `CueImageSource` (or Unify on `libMirage`):**
   - `CueImageSource::readAudioSectors()` (`src/source/cue_image_source.cpp`) currently opens and closes a fresh `std::ifstream` on every read chunk (`16` sectors / ~0.21s of audio), and `parse_cue_file()` (`src/source/cue_parser.cpp`) queries `std::filesystem` directly.
   - Replace `std::filesystem::path` + per-chunk `std::ifstream` with persistent handles to the library's file-like reader interface (or route `.cue` loading through `libMirage` once Option A is in place).
2. **Introduce a `DiscSource` Factory Accepting a Library / Virtual File Context:**
   - Extend `open_image_source()` / `ImageSource` (`src/source/disc_source.hpp`, `src/source/image_source.hpp`) to accept a library I/O provider alongside descriptor URIs or logical paths, while keeping a local-filesystem default implementation for standalone local files.
3. **Increase Buffering for Remote Sources:**
   - Default `PlaybackControllerConfig` (`src/playback/playback_controller.hpp`) uses `ringBufferSectors = 225` (3 seconds), `prebufferSectors = 30` (0.4 seconds), and `readChunkSectors = 16`.
   - For remote libraries, increasing `ringBufferSectors` (e.g., 750–1125 sectors / 10–15 seconds) and `readChunkSectors` reduces sensitivity to S3 latency spikes.
4. **Asynchronous Disc Opening in the GUI:**
   - Opening a remote disc involves network latency (fetching `.toc`/`.cue`, resolving metadata/cover art, and initial audio prebuffering). Constructing `DiscSource` and calling `PlaybackController::openSource()` should run asynchronously off the Dear ImGui render thread with a loading indicator in the UI.
