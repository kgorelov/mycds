#pragma once

#include "source/disc_source.hpp"
#include "source/local_file_stream.hpp"

#include <filesystem>
#include <memory>
#include <span>
#include <string>

namespace mycds {

class TocImageSource final : public DiscSource {
public:
    explicit TocImageSource(const std::filesystem::path& toc_path);
    TocImageSource(
        std::string descriptor_logical_name,
        LibraryStreamOpener stream_opener);
    ~TocImageSource() override;

    TocImageSource(const TocImageSource&) = delete;
    TocImageSource& operator=(const TocImageSource&) = delete;
    TocImageSource(TocImageSource&&) noexcept = default;
    TocImageSource& operator=(TocImageSource&&) noexcept = default;

    std::string getSourceKind() const override;
    std::string getSourcePath() const override;

    DiscInfo getDiscInfo() const override;
    std::vector<TrackInfo> getTracks() const override;

    DiscMetadata getDiscMetadata() const override;
    std::vector<TrackMetadata> getTrackMetadata() const override;

    std::vector<std::byte> readAudioSectors(
        std::int64_t startLba,
        std::uint32_t sectorCount) override;

    std::size_t readAudioSectors(
        std::int64_t startLba,
        std::uint32_t sectorCount,
        std::span<std::byte> destination) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    void initialize_loaded_disc(const std::string& path_str, bool use_stream_size_validation);
};

} // namespace mycds
