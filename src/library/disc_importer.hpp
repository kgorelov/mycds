#pragma once

#include "library/disc_enrichment.hpp"
#include "library/library.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace mycds::library {

struct ImportOptions {
    std::filesystem::path descriptorPath{};
    std::string edition{};
    bool allowDuplicateToc{false};
    bool enrich{true};
    EnrichmentOptions enrichmentOptions{};
    std::shared_ptr<const EnrichmentResult> preEnriched{};
    std::filesystem::path enrichmentCacheRoot{};
    std::function<void(std::string_view status)> onProgress{};
    std::function<void(std::uint64_t bytesDone, std::uint64_t bytesTotal)> onBytesProgress{};
    std::atomic<bool>* fetchingEnrichmentFlag{nullptr};
    std::atomic<bool>* cancelFlag{nullptr};
};

struct ImportResult {
    std::string discUid{};
    std::string tocSignature{};
    std::string title{};
    std::string performer{};
    std::uint64_t catalogRevision{0};
    std::size_t copiedFileCount{0};
    std::size_t artworkCount{0};
    std::size_t articleCount{0};
    std::vector<std::string> warnings{};
};

/// Imports an existing .cue or .toc disc image (+ companion audio files, sidecar
/// metadata, local scans, and optional online enrichment) into an ILibrary via a
/// single atomic transaction with early duplicate-TOC rejection.
class DiscImporter {
public:
    explicit DiscImporter(std::shared_ptr<DiscEnrichmentPipeline> enrichment_pipeline = nullptr);

    [[nodiscard]] ImportResult importImage(
        ILibrary& library,
        const ImportOptions& options) const;

private:
    std::shared_ptr<DiscEnrichmentPipeline> enrichment_pipeline_;
};

} // namespace mycds::library
