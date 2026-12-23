#include "domain/audio_format.hpp"
#include "library/library_error.hpp"
#include "library/random_access_stream.hpp"
#include "source/cue_image_source.hpp"
#include "source/image_source.hpp"
#include "source/local_file_stream.hpp"
#include "source/toc_image_source.hpp"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#include <gtest/gtest.h>

#ifdef MYCDS_HAVE_SNDFILE
#include <sndfile.h>
#endif

namespace mycds {
namespace {

namespace fs = std::filesystem;

class ScopedTempDir {
public:
    explicit ScopedTempDir(const std::string& label) {
        path_ = fs::temp_directory_path() /
                ("mycds_lib_p3_" + label + "_" + std::to_string(static_cast<long>(::getpid())) +
                 "_" + std::to_string(++counter_));
        fs::remove_all(path_);
        fs::create_directories(path_);
    }

    ~ScopedTempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }

    ScopedTempDir(const ScopedTempDir&) = delete;
    ScopedTempDir& operator=(const ScopedTempDir&) = delete;

    [[nodiscard]] const fs::path& path() const noexcept { return path_; }

private:
    static inline int counter_ = 0;
    fs::path path_{};
};

/// In-memory stateless stream simulating a remote object store with read-offset tracking.
class TrackingMemoryStream final : public library::ILibraryRandomAccessStream {
public:
    TrackingMemoryStream(
        std::string logical_name,
        std::vector<std::byte> bytes,
        std::shared_ptr<std::atomic<bool>> saw_full_sector_tail_read = nullptr)
        : logical_name_(std::move(logical_name)),
          bytes_(std::move(bytes)),
          saw_full_sector_tail_read_(std::move(saw_full_sector_tail_read)) {}

    std::string logicalName() const override { return logical_name_; }
    std::uint64_t size() const noexcept override { return static_cast<std::uint64_t>(bytes_.size()); }

    std::size_t readAt(std::uint64_t byteOffset, std::span<std::byte> destination) override {
        if (byteOffset >= bytes_.size() || destination.empty()) {
            return 0;
        }
        const std::size_t avail = bytes_.size() - static_cast<std::size_t>(byteOffset);
        const std::size_t to_copy = std::min(avail, destination.size());
        std::memcpy(destination.data(), bytes_.data() + static_cast<std::size_t>(byteOffset), to_copy);
        if (saw_full_sector_tail_read_ &&
            bytes_.size() >= AudioFormat::kBytesPerSector &&
            to_copy == AudioFormat::kBytesPerSector &&
            byteOffset == bytes_.size() - AudioFormat::kBytesPerSector) {
            saw_full_sector_tail_read_->store(true);
        }
        return to_copy;
    }

private:
    std::string logical_name_;
    std::vector<std::byte> bytes_;
    std::shared_ptr<std::atomic<bool>> saw_full_sector_tail_read_;
};

std::vector<std::byte> make_deterministic_pcm_le(std::size_t sector_count) {
    const std::size_t samples = sector_count * AudioFormat::kFramesPerSector * AudioFormat::kChannels;
    std::vector<std::byte> bytes(samples * sizeof(std::int16_t));
    for (std::size_t i = 0; i < samples; ++i) {
        const std::int16_t sample = static_cast<std::int16_t>(
            ((i * 131U) % 20000U) - 10000);
        bytes[i * 2U] = static_cast<std::byte>(sample & 0xFF);
        bytes[i * 2U + 1U] = static_cast<std::byte>((sample >> 8) & 0xFF);
    }
    return bytes;
}

std::vector<std::byte> bytes_from_string(const std::string& s) {
    std::vector<std::byte> out(s.size());
    std::memcpy(out.data(), s.data(), s.size());
    return out;
}

std::vector<std::byte> read_file_bytes(const fs::path& p) {
    std::ifstream in(p, std::ios::binary | std::ios::ate);
    EXPECT_TRUE(in.is_open()) << p;
    const auto sz = in.tellg();
    in.seekg(0, std::ios::beg);
    std::vector<std::byte> out(static_cast<std::size_t>(sz));
    if (sz > 0) {
        in.read(reinterpret_cast<char*>(out.data()), sz);
    }
    return out;
}

void write_file_bytes(const fs::path& p, const std::vector<std::byte>& bytes) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(out.is_open()) << p;
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    ASSERT_TRUE(out.good());
}

TEST(VirtualStreamBridgeTest, LocalFileRandomAccessStreamReadsPositionally) {
    ScopedTempDir tmp("local_stream");
    const fs::path bin = tmp.path() / "data.bin";
    const auto expected = make_deterministic_pcm_le(4);
    write_file_bytes(bin, expected);

    LocalFileRandomAccessStream stream(bin);
    EXPECT_EQ(stream.logicalName(), "data.bin");
    EXPECT_EQ(stream.size(), expected.size());

    // Read middle slice.
    std::vector<std::byte> buf(AudioFormat::kBytesPerSector);
    EXPECT_EQ(stream.readAt(AudioFormat::kBytesPerSector, buf), buf.size());
    EXPECT_EQ(std::memcmp(buf.data(), expected.data() + AudioFormat::kBytesPerSector, buf.size()), 0);

    // Read past EOF returns 0.
    EXPECT_EQ(stream.readAt(expected.size(), buf), 0U);
    EXPECT_EQ(stream.readAt(expected.size() + 100, buf), 0U);
}

TEST(VirtualStreamBridgeTest, TocBinVirtualStreamMatchesFilesystemAndAvoidsTailProbe) {
    ScopedTempDir tmp("toc_bin");
    constexpr std::size_t kTotalSectors = 20;
    const auto pcm_le = make_deterministic_pcm_le(kTotalSectors);
    auto pcm_be = pcm_le;
    swap_pcm16_byte_order(pcm_be);

    const std::string toc_text =
        "CD_DA\n"
        "TRACK AUDIO\n"
        "FILE \"album.bin\" 0 00:00:10\n"
        "TRACK AUDIO\n"
        "FILE \"album.bin\" 00:00:10 00:00:10\n";

    const fs::path toc_path = tmp.path() / "album.toc";
    const fs::path bin_path = tmp.path() / "album.bin";
    write_file_bytes(toc_path, bytes_from_string(toc_text));
    write_file_bytes(bin_path, pcm_be);

    TocImageSource direct(toc_path);

    auto saw_full_sector_tail_read = std::make_shared<std::atomic<bool>>(false);
    std::map<std::string, std::vector<std::byte>> files;
    files["album.toc"] = bytes_from_string(toc_text);
    files["album.bin"] = pcm_be;

    LibraryStreamOpener opener = [&](std::string_view logical)
        -> std::shared_ptr<library::ILibraryRandomAccessStream> {
        const auto it = files.find(std::string(logical));
        if (it == files.end()) {
            return nullptr;
        }
        return std::make_shared<TrackingMemoryStream>(
            it->first,
            it->second,
            (it->first == "album.bin") ? saw_full_sector_tail_read : nullptr);
    };

    auto virt = open_image_source("album.toc", opener);

    // During open, TocImageSource validates length in O(1) via G_SEEK_END + tell()
    // without issuing a 2352-byte EOF tail sector read. (Small magic-byte footer probes
    // from libMirage's filter-dmg/filter-xz plugins are expected.)
    EXPECT_FALSE(saw_full_sector_tail_read->load())
        << "Virtual TocImageSource should not issue an open-time 2352-byte EOF tail sector probe";

    EXPECT_EQ(virt->getDiscInfo().endLba, direct.getDiscInfo().endLba);
    ASSERT_EQ(virt->getTracks().size(), direct.getTracks().size());

    const auto direct_pcm = direct.readAudioSectors(0, kTotalSectors);
    const auto virt_pcm = virt->readAudioSectors(0, kTotalSectors);
    EXPECT_EQ(virt_pcm, direct_pcm);
    EXPECT_EQ(virt_pcm, pcm_le);
}

TEST(VirtualStreamBridgeTest, TocTruncatedVirtualStreamFailsValidation) {
    const std::string toc_text =
        "CD_DA\n"
        "TRACK AUDIO\n"
        "FILE \"short.bin\" 0 00:00:10\n";

    std::map<std::string, std::vector<std::byte>> files;
    files["short.toc"] = bytes_from_string(toc_text);
    files["short.bin"] = make_deterministic_pcm_le(5); // Truncated: 5 < 10 sectors

    LibraryStreamOpener opener = [&](std::string_view logical)
        -> std::shared_ptr<library::ILibraryRandomAccessStream> {
        const auto it = files.find(std::string(logical));
        if (it == files.end()) {
            return nullptr;
        }
        return std::make_shared<TrackingMemoryStream>(it->first, it->second);
    };

    EXPECT_THROW((void)TocImageSource("short.toc", opener), DiscSourceError);
}

TEST(VirtualStreamBridgeTest, CueBinVirtualStreamMatchesFilesystem) {
    ScopedTempDir tmp("cue_bin");
    constexpr std::size_t kTotalSectors = 16;
    const auto pcm_le = make_deterministic_pcm_le(kTotalSectors);
    const std::string cue_text =
        "PERFORMER \"Test Artist\"\n"
        "TITLE \"Test Album\"\n"
        "FILE \"disc.bin\" BINARY\n"
        "  TRACK 01 AUDIO\n"
        "    TITLE \"First\"\n"
        "    INDEX 01 00:00:00\n"
        "  TRACK 02 AUDIO\n"
        "    TITLE \"Second\"\n"
        "    INDEX 01 00:00:08\n";

    const fs::path cue_path = tmp.path() / "disc.cue";
    const fs::path bin_path = tmp.path() / "disc.bin";
    write_file_bytes(cue_path, bytes_from_string(cue_text));
    write_file_bytes(bin_path, pcm_le);

    CueImageSource direct(cue_path);

    std::map<std::string, std::vector<std::byte>> files;
    files["disc.cue"] = bytes_from_string(cue_text);
    files["disc.bin"] = pcm_le;

    LibraryStreamOpener opener = [&](std::string_view logical)
        -> std::shared_ptr<library::ILibraryRandomAccessStream> {
        const auto it = files.find(std::string(logical));
        if (it == files.end()) {
            return nullptr;
        }
        return std::make_shared<TrackingMemoryStream>(it->first, it->second);
    };

    auto virt = open_image_source("disc.cue", opener);
    EXPECT_EQ(virt->getDiscInfo().endLba, direct.getDiscInfo().endLba);
    EXPECT_EQ(virt->getDiscMetadata().title, "Test Album");
    EXPECT_EQ(virt->readAudioSectors(0, kTotalSectors), direct.readAudioSectors(0, kTotalSectors));
    EXPECT_EQ(virt->readAudioSectors(0, kTotalSectors), pcm_le);

    // Unsupported extension rejected cleanly.
    EXPECT_THROW((void)open_image_source("disc.iso", opener), DiscSourceError);
}

#ifdef MYCDS_HAVE_SNDFILE
TEST(VirtualStreamBridgeTest, TocFlacViaFilterSndfileMatchesFilesystem) {
    ScopedTempDir tmp("toc_flac");
    constexpr std::size_t kTotalSectors = 25;
    const auto pcm_le = make_deterministic_pcm_le(kTotalSectors);

    const fs::path flac_path = tmp.path() / "audio.flac";
    {
        SF_INFO sfinfo{};
        sfinfo.samplerate = static_cast<int>(AudioFormat::kSampleRate);
        sfinfo.channels = static_cast<int>(AudioFormat::kChannels);
        sfinfo.format = SF_FORMAT_FLAC | SF_FORMAT_PCM_16;
        SNDFILE* sf = sf_open(flac_path.c_str(), SFM_WRITE, &sfinfo);
        ASSERT_NE(sf, nullptr) << sf_strerror(nullptr);
        const sf_count_t total_frames = static_cast<sf_count_t>(kTotalSectors * AudioFormat::kFramesPerSector);
        const sf_count_t written = sf_writef_short(
            sf,
            reinterpret_cast<const short*>(pcm_le.data()),
            total_frames);
        sf_close(sf);
        ASSERT_EQ(written, total_frames);
    }

    const std::string toc_text =
        "CD_DA\n"
        "TRACK AUDIO\n"
        "AUDIOFILE \"audio.flac\" 0\n";
    const fs::path toc_path = tmp.path() / "audio.toc";
    write_file_bytes(toc_path, bytes_from_string(toc_text));

    TocImageSource direct(toc_path);

    std::map<std::string, std::vector<std::byte>> files;
    files["audio.toc"] = bytes_from_string(toc_text);
    files["audio.flac"] = read_file_bytes(flac_path);

    LibraryStreamOpener opener = [&](std::string_view logical)
        -> std::shared_ptr<library::ILibraryRandomAccessStream> {
        const auto it = files.find(std::string(logical));
        if (it == files.end()) {
            return nullptr;
        }
        return std::make_shared<TrackingMemoryStream>(it->first, it->second);
    };

    auto virt = open_image_source("audio.toc", opener);
    EXPECT_EQ(virt->getDiscInfo().endLba, direct.getDiscInfo().endLba);
    EXPECT_EQ(virt->readAudioSectors(0, kTotalSectors), direct.readAudioSectors(0, kTotalSectors));
    EXPECT_EQ(virt->readAudioSectors(0, kTotalSectors), pcm_le);

    // Bonus unlocked by Option B: .cue + .flac virtual streaming!
    const std::string cue_text =
        "PERFORMER \"FLAC Artist\"\n"
        "TITLE \"FLAC Album\"\n"
        "FILE \"audio.flac\" WAVE\n"
        "  TRACK 01 AUDIO\n"
        "    TITLE \"Track One\"\n"
        "    INDEX 01 00:00:00\n"
        "  TRACK 02 AUDIO\n"
        "    TITLE \"Track Two\"\n"
        "    INDEX 01 00:00:10\n";
    files["audio.cue"] = bytes_from_string(cue_text);
    auto cue_virt = open_image_source("audio.cue", opener);
    EXPECT_EQ(cue_virt->getDiscInfo().endLba, static_cast<std::int64_t>(kTotalSectors));
    ASSERT_EQ(cue_virt->getTracks().size(), 2U);
    EXPECT_EQ(cue_virt->readAudioSectors(0, kTotalSectors), pcm_le);
}
#endif

} // namespace
} // namespace mycds
