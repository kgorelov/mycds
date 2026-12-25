#include "source/sndfile_stream.hpp"

#include "domain/audio_format.hpp"
#include "library/library_error.hpp"
#include "source/disc_source.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <mutex>
#include <vector>

#ifdef MYCDS_HAVE_SNDFILE
#include <sndfile.h>
#endif

namespace mycds {

namespace {

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const unsigned char c : sv) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

#ifdef MYCDS_HAVE_SNDFILE

struct VioContext {
    std::shared_ptr<library::ILibraryRandomAccessStream> stream{};
    sf_count_t cursor{0};
};

sf_count_t vio_get_filelen(void* user_data) {
    auto* ctx = static_cast<VioContext*>(user_data);
    return static_cast<sf_count_t>(ctx->stream->size());
}

sf_count_t vio_seek(sf_count_t offset, int whence, void* user_data) {
    auto* ctx = static_cast<VioContext*>(user_data);
    const sf_count_t len = static_cast<sf_count_t>(ctx->stream->size());
    sf_count_t target = 0;
    switch (whence) {
        case SEEK_SET:
            target = offset;
            break;
        case SEEK_CUR:
            target = ctx->cursor + offset;
            break;
        case SEEK_END:
            target = len + offset;
            break;
        default:
            return -1;
    }
    if (target < 0) {
        return -1;
    }
    ctx->cursor = target;
    return target;
}

sf_count_t vio_read(void* ptr, sf_count_t count, void* user_data) {
    if (count <= 0) {
        return 0;
    }
    auto* ctx = static_cast<VioContext*>(user_data);
    try {
        const std::size_t n = ctx->stream->readAt(
            static_cast<std::uint64_t>(ctx->cursor),
            std::span<std::byte>(reinterpret_cast<std::byte*>(ptr), static_cast<std::size_t>(count)));
        ctx->cursor += static_cast<sf_count_t>(n);
        return static_cast<sf_count_t>(n);
    } catch (...) {
        return 0;
    }
}

sf_count_t vio_write(const void* /*ptr*/, sf_count_t /*count*/, void* /*user_data*/) {
    return 0;
}

sf_count_t vio_tell(void* user_data) {
    auto* ctx = static_cast<VioContext*>(user_data);
    return ctx->cursor;
}

class SndfilePcmRandomAccessStream final : public library::ILibraryRandomAccessStream {
public:
    explicit SndfilePcmRandomAccessStream(
        std::shared_ptr<library::ILibraryRandomAccessStream> encoded_stream)
        : logical_name_(encoded_stream->logicalName()) {
        vio_ctx_ = std::make_unique<VioContext>();
        vio_ctx_->stream = std::move(encoded_stream);

        static SF_VIRTUAL_IO kVio = {
            .get_filelen = vio_get_filelen,
            .seek = vio_seek,
            .read = vio_read,
            .write = vio_write,
            .tell = vio_tell,
        };

        SF_INFO info{};
        sndfile_ = sf_open_virtual(&kVio, SFM_READ, &info, vio_ctx_.get());
        if (!sndfile_) {
            throw DiscSourceError(
                DiscSourceErrorKind::CorruptImage,
                "Failed to decode audio stream '" + logical_name_ + "': " +
                    sf_strerror(nullptr));
        }

        if (info.samplerate != static_cast<int>(AudioFormat::kSampleRate) ||
            info.channels != static_cast<int>(AudioFormat::kChannels)) {
            const int sr = info.samplerate;
            const int ch = info.channels;
            sf_close(sndfile_);
            sndfile_ = nullptr;
            throw DiscSourceError(
                DiscSourceErrorKind::UnsupportedLayout,
                "Audio stream '" + logical_name_ + "' has unsupported format (" +
                    std::to_string(sr) + " Hz, " + std::to_string(ch) +
                    " ch); expected 44100 Hz stereo");
        }

        if (info.frames < 0) {
            sf_close(sndfile_);
            sndfile_ = nullptr;
            throw DiscSourceError(
                DiscSourceErrorKind::CorruptImage,
                "Audio stream '" + logical_name_ + "' reports invalid frame count");
        }

        total_frames_ = static_cast<std::uint64_t>(info.frames);
        pcm_size_bytes_ = total_frames_ * AudioFormat::kBytesPerSampleFrame;
    }

    ~SndfilePcmRandomAccessStream() override {
        if (sndfile_) {
            sf_close(sndfile_);
            sndfile_ = nullptr;
        }
    }

    SndfilePcmRandomAccessStream(const SndfilePcmRandomAccessStream&) = delete;
    SndfilePcmRandomAccessStream& operator=(const SndfilePcmRandomAccessStream&) = delete;

    std::string logicalName() const override { return logical_name_; }
    std::uint64_t size() const noexcept override { return pcm_size_bytes_; }

    std::size_t readAt(
        std::uint64_t byteOffset,
        std::span<std::byte> destination) override {
        if (destination.empty() || byteOffset >= pcm_size_bytes_) {
            return 0;
        }

        std::lock_guard<std::mutex> lock(mutex_);
        const std::uint64_t max_bytes =
            std::min<std::uint64_t>(destination.size(), pcm_size_bytes_ - byteOffset);
        const std::uint64_t frame_bytes = AudioFormat::kBytesPerSampleFrame;

        const std::uint64_t start_frame = byteOffset / frame_bytes;
        const std::size_t lead_skip = static_cast<std::size_t>(byteOffset % frame_bytes);
        const std::uint64_t end_byte = byteOffset + max_bytes;
        const std::uint64_t end_frame = (end_byte + frame_bytes - 1U) / frame_bytes;
        const std::uint64_t frames_needed = end_frame - start_frame;

        if (cursor_frame_ != start_frame) {
            if (sf_seek(sndfile_, static_cast<sf_count_t>(start_frame), SEEK_SET) < 0) {
                throw library::LibraryError(
                    library::LibraryErrorKind::IoError,
                    "sf_seek failed on '" + logical_name_ + "': " + sf_strerror(sndfile_));
            }
            cursor_frame_ = start_frame;
        }

        // Fast path: frame-aligned read directly into caller buffer.
        if (lead_skip == 0 && (max_bytes % frame_bytes) == 0) {
            const sf_count_t frames_read = sf_readf_short(
                sndfile_,
                reinterpret_cast<short*>(destination.data()),
                static_cast<sf_count_t>(frames_needed));
            if (frames_read < 0) {
                throw library::LibraryError(
                    library::LibraryErrorKind::IoError,
                    "sf_readf_short failed on '" + logical_name_ + "': " + sf_strerror(sndfile_));
            }
            cursor_frame_ += static_cast<std::uint64_t>(frames_read);
            return static_cast<std::size_t>(frames_read) * frame_bytes;
        }

        // General path: unaligned byte offsets via scratch buffer.
        std::vector<std::byte> scratch(static_cast<std::size_t>(frames_needed * frame_bytes));
        const sf_count_t frames_read = sf_readf_short(
            sndfile_,
            reinterpret_cast<short*>(scratch.data()),
            static_cast<sf_count_t>(frames_needed));
        if (frames_read < 0) {
            throw library::LibraryError(
                library::LibraryErrorKind::IoError,
                "sf_readf_short failed on '" + logical_name_ + "': " + sf_strerror(sndfile_));
        }
        cursor_frame_ += static_cast<std::uint64_t>(frames_read);

        const std::size_t avail_bytes =
            static_cast<std::size_t>(frames_read) * frame_bytes;
        if (avail_bytes <= lead_skip) {
            return 0;
        }
        const std::size_t to_copy = std::min<std::size_t>(max_bytes, avail_bytes - lead_skip);
        std::memcpy(destination.data(), scratch.data() + lead_skip, to_copy);
        return to_copy;
    }

private:
    std::string logical_name_;
    std::unique_ptr<VioContext> vio_ctx_{};
    SNDFILE* sndfile_{nullptr};
    std::uint64_t total_frames_{0};
    std::uint64_t pcm_size_bytes_{0};
    std::uint64_t cursor_frame_{0};
    std::mutex mutex_{};
};

#endif

} // namespace

bool is_sndfile_extension(std::string_view logical_filename) noexcept {
    const std::string ext =
        to_lower_ascii(std::filesystem::path(logical_filename).extension().string());
    return ext == ".flac" || ext == ".wav" || ext == ".wave" ||
           ext == ".aif" || ext == ".aiff" || ext == ".ogg" || ext == ".wv";
}

SndfileTags read_sndfile_tags(const std::filesystem::path& audio_path) {
    SndfileTags tags{};
#ifdef MYCDS_HAVE_SNDFILE
    SF_INFO info{};
    SNDFILE* sf = sf_open(audio_path.c_str(), SFM_READ, &info);
    if (!sf) {
        return tags;
    }
    auto get_str = [&](int id) -> std::string {
        const char* s = sf_get_string(sf, id);
        return (s != nullptr) ? std::string(s) : std::string{};
    };
    tags.title = get_str(SF_STR_TITLE);
    tags.artist = get_str(SF_STR_ARTIST);
    tags.album = get_str(SF_STR_ALBUM);
    tags.date = get_str(SF_STR_DATE);
    tags.genre = get_str(SF_STR_GENRE);

    const std::string trk_str = get_str(SF_STR_TRACKNUMBER);
    if (!trk_str.empty()) {
        int val = 0;
        bool has_digit = false;
        for (const unsigned char c : trk_str) {
            if (std::isdigit(c)) {
                has_digit = true;
                val = val * 10 + static_cast<int>(c - '0');
                if (val > 999) break;
            } else if (has_digit) {
                break;
            }
        }
        if (has_digit && val > 0 && val <= 99) {
            tags.trackNumber = val;
        }
    }
    sf_close(sf);
#else
    (void)audio_path;
#endif
    return tags;
}

std::shared_ptr<library::ILibraryRandomAccessStream> open_sndfile_pcm_stream(
    std::shared_ptr<library::ILibraryRandomAccessStream> encoded_stream) {
    if (!encoded_stream) {
        throw DiscSourceError(
            DiscSourceErrorKind::OpenFailed,
            "Cannot open libsndfile decoder on null stream");
    }
#ifdef MYCDS_HAVE_SNDFILE
    return std::make_shared<SndfilePcmRandomAccessStream>(std::move(encoded_stream));
#else
    throw DiscSourceError(
        DiscSourceErrorKind::UnsupportedLayout,
        "Compressed audio decoding ('" + encoded_stream->logicalName() +
            "') requires libsndfile support at build time");
#endif
}

} // namespace mycds
