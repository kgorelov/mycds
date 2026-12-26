#include "gui/state/gui_session_state.h"

#include "library/disc_enrichment.hpp"
#include "library/disc_identity.hpp"
#include "library/disc_importer.hpp"
#include "library/library_error.hpp"
#include "library/mock_library.hpp"
#include "metadata/cddb_disc_id.hpp"
#include "source/image_source.hpp"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <utility>

namespace mycds::gui {

struct GuiSessionState::RecordImportJob {
    bool active{false};
    std::atomic<bool> done{false};
    std::atomic<bool> cancel_requested{false};
    std::atomic<bool> fetching_enrichment{false};
    std::atomic<std::uint32_t> progress_bp{0}; // 0..10000 basis points
    std::thread worker{};
    std::mutex mutex{};
    std::vector<std::string> touched_library_ids{};
    std::string result_summary{};
    bool result_is_error{false};
};

struct GuiSessionState::EnrichmentJob {
    bool active{false};
    std::string toc_sig{};
    std::atomic<bool> done{false};
    std::atomic<bool> cancel_requested{false};
    std::thread worker{};
    std::mutex mutex{};
    std::shared_ptr<mycds::library::EnrichmentResult> result{};
    bool failed{false};
};

std::shared_ptr<mycds::library::ILibrary> LibraryScreenViewState::resolve_library(
    std::string_view library_id) const {
    if (library_id.empty()) {
        return nullptr;
    }
    if (const auto* managed = manager.findById(library_id)) {
        return managed->library;
    }
    return nullptr;
}

CachedTextureInfo LibraryScreenViewState::load_entry_artwork(
    const LibraryEntry& entry,
    mycds::library::ArtworkRole role,
    std::uint32_t index,
    mycds::library::ArtworkVariant variant) {
    if (entry.libraryId.empty()) {
        return {};
    }
    const auto* managed = manager.findById(entry.libraryId);
    if (!managed || !managed->library) {
        return {};
    }
    return artwork_textures.get_or_load(
        managed->library.get(),
        managed->cache.get(),
        entry.discUid,
        role,
        index,
        variant);
}

GuiSessionState::GuiSessionState()
    : model() {
    auto mock_lib = mycds::library::create_default_mock_library();
    const std::string mock_id = mock_lib->getLibraryInfo().libraryId;
    library_screen.manager.registerLibraryInstance(std::move(mock_lib), true);
    select_managed_library(mock_id);
}

GuiSessionState::GuiSessionState(mycds::PlaybackControllerConfig controller_config)
    : model(std::move(controller_config)) {
    auto mock_lib = mycds::library::create_default_mock_library();
    const std::string mock_id = mock_lib->getLibraryInfo().libraryId;
    library_screen.manager.registerLibraryInstance(std::move(mock_lib), true);
    select_managed_library(mock_id);
}

GuiSessionState::~GuiSessionState() {
    cancel_record_import();
    cancel_background_enrichment();
}

bool GuiSessionState::is_record_import_active() const noexcept {
    return record_job_ && record_job_->active;
}

bool GuiSessionState::is_enrichment_active() const noexcept {
    return (enrichment_job_ && enrichment_job_->active) ||
           (record_job_ && record_job_->active &&
            record_job_->fetching_enrichment.load(std::memory_order_relaxed));
}

void GuiSessionState::invalidate_record_check_cache() noexcept {
    record_check_key_.clear();
}

bool GuiSessionState::can_record_current_disc(std::string* out_reason) const {
    auto set_reason = [&](const std::string& msg) {
        if (out_reason) *out_reason = msg;
    };

    if (is_record_import_active()) {
        set_reason("Recording to Library... (Click or press Stop to cancel)");
        return false;
    }
    if (!model.has_real_source() || !model.has_disc()) {
        set_reason("Load a disc image to record to library");
        return false;
    }
    if (model.source_is_device()) {
        set_reason("Physical CD ripping is not yet implemented");
        return false;
    }

    const auto targets = library_screen.manager.importTargetLibraries();
    if (targets.empty()) {
        set_reason("Enable 'Import' on at least one online writable library in Settings");
        return false;
    }

    const std::string& src_path = model.source_path();
    const auto& layout = model.disc_layout();
    std::string toc_sig;
    try {
        toc_sig = mycds::library::compute_toc_signature(layout.discInfo, layout.tracks);
    } catch (...) {
        set_reason("Cannot compute disc signature");
        return false;
    }

    std::string cache_key = src_path + "|" + toc_sig;
    for (const auto* t : targets) {
        cache_key += "|" + t->config.libraryId;
    }
    if (cache_key == record_check_key_) {
        set_reason(record_check_cached_reason_);
        return record_check_cached_result_;
    }

    record_check_key_ = cache_key;
    std::error_code ec;
    const bool valid_src = !src_path.empty() && std::filesystem::exists(src_path, ec) &&
        (std::filesystem::is_regular_file(src_path, ec) || std::filesystem::is_directory(src_path, ec));
    if (!valid_src) {
        record_check_cached_result_ = false;
        record_check_cached_reason_ = "Already in library";
        set_reason(record_check_cached_reason_);
        return false;
    }

    std::size_t missing_count = 0;
    for (const auto* t : targets) {
        try {
            if (t->library && t->library->findDiscsByToc(toc_sig).empty()) {
                ++missing_count;
            }
        } catch (...) {
            ++missing_count;
        }
    }

    if (missing_count == 0U) {
        record_check_cached_result_ = false;
        record_check_cached_reason_ = (targets.size() == 1U)
            ? ("Already in library '" + targets.front()->config.displayName + "'")
            : "Already in all import libraries";
        set_reason(record_check_cached_reason_);
        return false;
    }

    record_check_cached_result_ = true;
    record_check_cached_reason_ = (missing_count == 1U)
        ? "Record Image to Library"
        : ("Record Image to " + std::to_string(missing_count) + " Libraries");
    set_reason(record_check_cached_reason_);
    return true;
}

bool GuiSessionState::start_record_import(
    const std::filesystem::path& descriptor_path,
    bool close_eject_menu) {
    if (is_record_import_active()) {
        return false;
    }

    std::error_code ec;
    const bool valid_target = !descriptor_path.empty() && std::filesystem::exists(descriptor_path, ec) &&
        (std::filesystem::is_regular_file(descriptor_path, ec) ||
         std::filesystem::is_directory(descriptor_path, ec));
    if (!valid_target) {
        image_screen.import_status = "Import failed: file or audio directory not found.";
        image_screen.import_status_is_error = true;
        return false;
    }

    library_screen.manager.refreshOnlineStatus();
    const auto raw_targets = library_screen.manager.importTargetLibraries();
    if (raw_targets.empty()) {
        image_screen.import_status = "Import failed: no enabled, online, writable library has Import enabled.";
        image_screen.import_status_is_error = true;
        return false;
    }

    struct TargetCopy {
        std::shared_ptr<mycds::library::ILibrary> library{};
        std::string library_id{};
        std::string display_name{};
    };
    std::vector<TargetCopy> targets;
    targets.reserve(raw_targets.size());
    for (auto* t : raw_targets) {
        targets.push_back(TargetCopy{
            .library = t->library,
            .library_id = t->config.libraryId,
            .display_name = t->config.displayName,
        });
    }

    // Ensure the image is open on the main deck so its real tracks/title/duration
    // appear while the red counter scans through the disc.
    if (model.source_path() != descriptor_path.string()) {
        library_screen.active_disc_uid.clear();
        disk_info_screen.enriched_inlay_index = 0;
        try {
            auto src = mycds::open_image_source(descriptor_path.string());
            std::string open_err;
            if (!model.open_disc_source(std::move(src), &open_err)) {
                image_screen.import_status = "Import failed: " + open_err;
                image_screen.import_status_is_error = true;
                return false;
            }
        } catch (const std::exception& ex) {
            image_screen.import_status = std::string("Import failed: ") + ex.what();
            image_screen.import_status_is_error = true;
            return false;
        }
    }

    // Immediately engage record mode so the display turns red and the Record button
    // stays pushed on the very same frame without waiting for network enrichment.
    if (close_eject_menu) {
        model.close_eject_menu();
    }
    model.start_recording_external();

    // Reuse already-fetched enrichment if it matches the currently loaded disc.
    std::shared_ptr<const mycds::library::EnrichmentResult> pre_enriched;
    std::string current_toc_sig;
    if (model.has_real_source() && model.has_disc()) {
        try {
            current_toc_sig = mycds::library::compute_toc_signature(
                model.disc_layout().discInfo, model.disc_layout().tracks);
        } catch (...) {
        }
    }
    if (!current_toc_sig.empty() && current_toc_sig == cached_enrichment_toc_sig_ &&
        cached_enrichment_ && !enrichment_job_) {
        pre_enriched = cached_enrichment_;
    }

    auto job = std::make_unique<RecordImportJob>();
    job->active = true;
    RecordImportJob* job_ptr = job.get();

    const std::filesystem::path desc_copy = descriptor_path;
    const std::size_t target_count = targets.size();
    job->worker = std::thread([job_ptr, desc_copy, targets = std::move(targets), target_count, pre_enriched]() {
        mycds::library::DiscImporter importer;
        std::size_t imported_count = 0;
        std::size_t already_exists_count = 0;
        std::size_t failed_count = 0;
        bool cancelled = false;
        std::string disc_label;
        std::string last_error;
        std::string single_name;
        std::vector<std::string> touched;

        for (std::size_t i = 0; i < target_count; ++i) {
            if (job_ptr->cancel_requested.load(std::memory_order_relaxed)) {
                cancelled = true;
                break;
            }
            const auto& target = targets[i];
            single_name = target.display_name;
            try {
                const auto res = importer.importImage(
                    *target.library,
                    mycds::library::ImportOptions{
                        .descriptorPath = desc_copy,
                        .enrich = true,
                        .preEnriched = pre_enriched,
                        .onBytesProgress = [job_ptr, i, target_count](
                                               std::uint64_t done, std::uint64_t total) {
                            const double inner = (total > 0U)
                                ? std::clamp(static_cast<double>(done) / static_cast<double>(total), 0.0, 1.0)
                                : 1.0;
                            const double overall =
                                (static_cast<double>(i) + inner) / static_cast<double>(target_count);
                            job_ptr->progress_bp.store(
                                static_cast<std::uint32_t>(std::clamp(overall * 10000.0, 0.0, 10000.0)),
                                std::memory_order_relaxed);
                        },
                        .fetchingEnrichmentFlag = &job_ptr->fetching_enrichment,
                        .cancelFlag = &job_ptr->cancel_requested,
                    });
                if (disc_label.empty()) {
                    disc_label = (res.performer.empty() ? "Unknown" : res.performer) +
                        " - " + (res.title.empty() ? res.discUid.substr(0, 8) : res.title);
                }
                ++imported_count;
                touched.push_back(target.library_id);
            } catch (const mycds::library::LibraryError& ex) {
                if (ex.kind() == mycds::library::LibraryErrorKind::Cancelled) {
                    cancelled = true;
                    break;
                }
                if (ex.kind() == mycds::library::LibraryErrorKind::AlreadyExists) {
                    ++already_exists_count;
                } else {
                    ++failed_count;
                    last_error = target.display_name + ": " + ex.what();
                }
            } catch (const std::exception& ex) {
                ++failed_count;
                last_error = target.display_name + ": " + ex.what();
            }
            const double overall = static_cast<double>(i + 1U) / static_cast<double>(target_count);
            job_ptr->progress_bp.store(
                static_cast<std::uint32_t>(std::clamp(overall * 10000.0, 0.0, 10000.0)),
                std::memory_order_relaxed);
        }

        std::string summary;
        if (cancelled) {
            summary = "Import cancelled.";
        } else if (target_count == 1U && imported_count == 1U) {
            summary = "Imported to '" + single_name + "': " + disc_label;
        } else if (imported_count > 0U) {
            summary = "Imported to " + std::to_string(imported_count) + " " +
                (imported_count == 1U ? "library" : "libraries");
            if (!disc_label.empty()) summary += ": " + disc_label;
        } else if (already_exists_count > 0U && failed_count == 0U) {
            summary = "Already exists in " + std::to_string(already_exists_count) + " " +
                (already_exists_count == 1U ? "library" : "libraries");
        } else {
            summary = "Import failed";
        }

        std::string details;
        if (!cancelled) {
            if (imported_count > 0U && already_exists_count > 0U) {
                details += std::to_string(already_exists_count) + " already existed";
            }
            if (failed_count > 0U) {
                if (!details.empty()) details += ", ";
                details += std::to_string(failed_count) + " failed (" + last_error + ")";
            }
            if (!details.empty()) {
                summary += " [" + details + "]";
            }
        }

        {
            std::lock_guard<std::mutex> lock(job_ptr->mutex);
            job_ptr->touched_library_ids = std::move(touched);
            job_ptr->result_summary = std::move(summary);
            job_ptr->result_is_error = (!cancelled && failed_count > 0U && imported_count == 0U);
        }
        job_ptr->done.store(true, std::memory_order_release);
    });

    record_job_ = std::move(job);
    invalidate_record_check_cache();
    return true;
}

void GuiSessionState::cancel_record_import() {
    if (!record_job_) {
        return;
    }
    record_job_->cancel_requested.store(true, std::memory_order_relaxed);
    if (record_job_->worker.joinable()) {
        record_job_->worker.join();
    }
    record_job_->active = false;
    model.finish_recording_external();
    std::string summary;
    bool is_err = false;
    {
        std::lock_guard<std::mutex> lock(record_job_->mutex);
        summary = record_job_->result_summary.empty() ? "Import cancelled." : record_job_->result_summary;
        is_err = record_job_->result_is_error;
    }
    image_screen.import_status = std::move(summary);
    image_screen.import_status_is_error = is_err;
    record_job_.reset();
    invalidate_record_check_cache();
}

void GuiSessionState::poll_record_import() {
    if (!record_job_ || !record_job_->active) {
        return;
    }
    if (!model.is_recording()) {
        cancel_record_import();
        return;
    }
    if (record_job_->done.load(std::memory_order_acquire)) {
        if (record_job_->worker.joinable()) {
            record_job_->worker.join();
        }
        std::vector<std::string> touched;
        std::string summary;
        bool is_err = false;
        {
            std::lock_guard<std::mutex> lock(record_job_->mutex);
            touched = std::move(record_job_->touched_library_ids);
            summary = std::move(record_job_->result_summary);
            is_err = record_job_->result_is_error;
        }
        record_job_.reset();
        model.finish_recording_external();
        if (model.cloud_status() == CloudStatus::Fetching) {
            model.set_cloud_status(is_err ? CloudStatus::Failed : CloudStatus::Succeeded);
        }

        bool refresh_selected = (library_screen.selected_library_id == "__all__" && !touched.empty());
        for (const auto& id : touched) {
            if (id == library_screen.selected_library_id) {
                refresh_selected = true;
            }
            try {
                (void)library_screen.manager.syncLibrary(id);
            } catch (...) {
            }
        }
        if (refresh_selected && !library_screen.selected_library_id.empty()) {
            select_managed_library(library_screen.selected_library_id);
        }

        image_screen.import_status = std::move(summary);
        image_screen.import_status_is_error = is_err;
        invalidate_record_check_cache();
        return;
    }

    if (record_job_->fetching_enrichment.load(std::memory_order_relaxed)) {
        model.set_cloud_status(CloudStatus::Fetching);
    } else if (model.cloud_status() == CloudStatus::Fetching && !enrichment_job_) {
        model.set_cloud_status(CloudStatus::Succeeded);
    }

    const double frac = static_cast<double>(record_job_->progress_bp.load(std::memory_order_relaxed)) / 10000.0;
    model.set_recording_progress(frac);
}

void GuiSessionState::cancel_background_enrichment() {
    if (!enrichment_job_) {
        return;
    }
    enrichment_job_->cancel_requested.store(true, std::memory_order_relaxed);
    if (enrichment_job_->worker.joinable()) {
        enrichment_job_->worker.join();
    }
    enrichment_job_.reset();
    if (model.cloud_status() == CloudStatus::Fetching) {
        model.set_cloud_status(CloudStatus::Inactive);
    }
}

void GuiSessionState::poll_background_enrichment() {
    if (enrichment_job_ && enrichment_job_->active) {
        if (enrichment_job_->done.load(std::memory_order_acquire)) {
            if (enrichment_job_->worker.joinable()) {
                enrichment_job_->worker.join();
            }
            std::shared_ptr<mycds::library::EnrichmentResult> res;
            std::string finished_toc;
            bool failed = false;
            {
                std::lock_guard<std::mutex> lock(enrichment_job_->mutex);
                res = std::move(enrichment_job_->result);
                finished_toc = enrichment_job_->toc_sig;
                failed = enrichment_job_->failed;
            }
            enrichment_job_.reset();

            if (res) {
                for (const auto& art : res->artworks) {
                    const std::string key =
                        "enrich:" + finished_toc + ":" +
                        std::to_string(static_cast<int>(art.role)) + ":" +
                        std::to_string(art.index);
                    library_screen.artwork_textures.invalidate_disc(key);
                }
                cached_enrichment_toc_sig_ = finished_toc;
                cached_enrichment_ = res;
                model.apply_enrichment_metadata(res->discMetadata, res->trackMetadata);
                model.set_cloud_status(failed ? CloudStatus::Failed : CloudStatus::Succeeded);
            } else {
                model.set_cloud_status(CloudStatus::Failed);
            }
        } else {
            model.set_cloud_status(CloudStatus::Fetching);
        }
        return;
    }

    if (is_record_import_active()) {
        return;
    }

    if (!model.has_real_source() || model.is_loading_disc() || !model.has_disc()) {
        if (!model.has_disc() && !model.is_loading_disc()) {
            library_screen.active_disc_uid.clear();
            disk_info_screen.enriched_inlay_index = 0;
        }
        if (!last_enrichment_toc_sig_.empty()) {
            last_enrichment_toc_sig_.clear();
            cached_enrichment_toc_sig_.clear();
            cached_enrichment_.reset();
            model.set_cloud_status(CloudStatus::Inactive);
        }
        return;
    }

    const auto& layout = model.disc_layout();
    std::string toc_sig;
    try {
        toc_sig = mycds::library::compute_toc_signature(layout.discInfo, layout.tracks);
    } catch (...) {
        return;
    }
    if (toc_sig.empty() || toc_sig == last_enrichment_toc_sig_) {
        return;
    }
    last_enrichment_toc_sig_ = toc_sig;
    cached_enrichment_toc_sig_.clear();
    cached_enrichment_.reset();
    disk_info_screen.enriched_inlay_index = 0;

    // Skip network enrichment if this disc is already present in an enabled library.
    for (const auto& m : library_screen.manager.libraries()) {
        if (!m.config.enabled || !m.online || !m.library) continue;
        try {
            if (!m.library->findDiscsByToc(toc_sig).empty()) {
                model.set_cloud_status(CloudStatus::Inactive);
                return;
            }
        } catch (...) {
        }
    }

    // Defensive backstop: this disc is not in any enabled library, so never let
    // a stale library active_disc_uid leak its cover artwork onto this disc.
    library_screen.active_disc_uid.clear();

    // Scan local companion assets (e.g. cover.jpg or images/cover.jpg inside the
    // album directory) so local artwork renders immediately and fills gaps even
    // when an enrichment cache entry exists without artwork.
    const mycds::DiscInfo disc_info = layout.discInfo;
    const std::vector<mycds::TrackInfo> tracks = layout.tracks;
    const mycds::DiscMetadata embedded_disc = layout.discMetadata;
    const std::vector<mycds::TrackMetadata> embedded_tracks = layout.trackMetadata;
    const std::filesystem::path src_path(model.source_path());

    std::string cddb_id;
    try {
        cddb_id = mycds::calculate_cddb_disc_id(disc_info, tracks).discIdHex;
    } catch (...) {
    }
    mycds::library::LocalCompanionAssets local_assets;
    if (!src_path.empty() && src_path.string().rfind("/dev/", 0) != 0) {
        std::error_code ec;
        if (std::filesystem::exists(src_path, ec)) {
            local_assets = mycds::library::scan_local_companion_assets(src_path, cddb_id);
        }
    }

    // Fast path: reuse local enrichment cache with zero network traffic, while
    // still filling missing (or lower-resolution) slots from local companion scans.
    if (auto cached = mycds::library::load_enrichment_cache(toc_sig)) {
        for (const auto& local_art : local_assets.artworks) {
            auto it = std::find_if(
                cached->artworks.begin(), cached->artworks.end(),
                [&](const mycds::library::DiscoveredArtwork& a) {
                    return a.role == local_art.role && a.index == local_art.index;
                });
            if (it == cached->artworks.end()) {
                cached->artworks.push_back(local_art);
                const std::string key =
                    "enrich:" + toc_sig + ":" +
                    std::to_string(static_cast<int>(local_art.role)) + ":" +
                    std::to_string(local_art.index);
                library_screen.artwork_textures.invalidate_disc(key);
            } else if (mycds::library::is_higher_quality_image(local_art.data, it->data)) {
                *it = local_art;
                const std::string key =
                    "enrich:" + toc_sig + ":" +
                    std::to_string(static_cast<int>(local_art.role)) + ":" +
                    std::to_string(local_art.index);
                library_screen.artwork_textures.invalidate_disc(key);
            }
        }
        auto shared = std::make_shared<mycds::library::EnrichmentResult>(std::move(*cached));
        cached_enrichment_toc_sig_ = toc_sig;
        cached_enrichment_ = shared;
        model.apply_enrichment_metadata(shared->discMetadata, shared->trackMetadata);
        model.set_cloud_status(CloudStatus::Succeeded);
        return;
    }

    if (!local_assets.artworks.empty()) {
        auto immediate = std::make_shared<mycds::library::EnrichmentResult>();
        immediate->artworks = local_assets.artworks;
        cached_enrichment_toc_sig_ = toc_sig;
        cached_enrichment_ = immediate;
    }

    // Spawn background enrichment and flash the CLOUD indicator rapidly.
    auto job = std::make_unique<EnrichmentJob>();
    job->active = true;
    job->toc_sig = toc_sig;
    EnrichmentJob* job_ptr = job.get();

    model.set_cloud_status(CloudStatus::Fetching);
    job->worker = std::thread(
        [job_ptr, toc_sig, disc_info, tracks, embedded_disc, embedded_tracks,
         local_assets = std::move(local_assets)]() {
        try {
            mycds::library::DiscEnrichmentPipeline pipeline;
            mycds::library::EnrichmentResult res = pipeline.enrich(
                disc_info, tracks, embedded_disc, embedded_tracks, local_assets);
            mycds::library::save_enrichment_cache(toc_sig, res);
            const bool had_error = !res.warnings.empty() && res.discMetadata.title.empty();
            {
                std::lock_guard<std::mutex> lock(job_ptr->mutex);
                job_ptr->result = std::make_shared<mycds::library::EnrichmentResult>(std::move(res));
                job_ptr->failed = had_error;
            }
        } catch (...) {
            std::lock_guard<std::mutex> lock(job_ptr->mutex);
            job_ptr->failed = true;
        }
        job_ptr->done.store(true, std::memory_order_release);
    });

    enrichment_job_ = std::move(job);
}

void GuiSessionState::select_managed_library(std::string_view library_id) {
    library_screen.manager.refreshOnlineStatus();
    if (library_id.empty()) {
        library_screen.selected_library_id.clear();
        library_screen.catalog.load_from_snapshots({});
        library_screen.playlists.clear();
        disk_info_screen.info.sync_from_entry(nullptr);
        return;
    }

    std::vector<mycds::library::LibraryCacheSnapshot> snapshots;
    std::vector<mycds::library::PlaylistSummary> playlists;
    if (library_id == "__all__") {
        library_screen.selected_library_id = "__all__";
        for (const auto& entry : library_screen.manager.libraries()) {
            if (!entry.config.enabled) continue;
            try {
                auto res = library_screen.manager.syncLibrary(entry.config.libraryId);
                res.snapshot.libraryInfo.libraryId = entry.config.libraryId;
                playlists.insert(
                    playlists.end(),
                    res.snapshot.playlists.begin(),
                    res.snapshot.playlists.end());
                snapshots.push_back(std::move(res.snapshot));
            } catch (...) {
                // Skip offline libraries lacking a local cache.
            }
        }
    } else {
        auto* managed = library_screen.manager.findById(library_id);
        if (!managed) {
            return;
        }
        library_screen.selected_library_id = managed->config.libraryId;
        try {
            auto sync_res = library_screen.manager.syncLibrary(managed->config.libraryId);
            sync_res.snapshot.libraryInfo.libraryId = managed->config.libraryId;
            playlists = sync_res.snapshot.playlists;
            snapshots.push_back(std::move(sync_res.snapshot));
        } catch (...) {
            // Keep view empty if offline without a local cache.
        }
    }

    library_screen.catalog.load_from_snapshots(snapshots);
    library_screen.playlists = std::move(playlists);
    const LibraryEntry* active = library_screen.active_disc_uid.empty()
        ? library_screen.catalog.find_by_album(model.artist_name(), model.album_title())
        : library_screen.catalog.find_by_disc_uid(library_screen.active_disc_uid);
    disk_info_screen.info.sync_from_entry(active);
}

void GuiSessionState::load_configured_libraries_from_settings(const AppSettings& settings) {
    if (settings.libraries.has_value()) {
        library_screen.manager.clear();
        for (const auto& cfg : *settings.libraries) {
            try {
                if (cfg.type == mycds::library::LibraryType::Mock) {
                    (void)library_screen.manager.addMockLibrary(
                        cfg.display_name, cfg.library_id, cfg.enabled, cfg.import_enabled);
                } else if (!cfg.path.empty()) {
                    (void)library_screen.manager.addOrOpenLocalLibrary(
                        cfg.path, cfg.display_name, false, cfg.library_id, cfg.enabled, cfg.import_enabled);
                }
            } catch (...) {
                // Keep startup resilient if a configured library cannot be opened.
            }
        }
    }
    if (!settings.active_library_id.empty()) {
        if (settings.active_library_id == "__all__") {
            select_managed_library("__all__");
            return;
        }
        if (const auto* m = library_screen.manager.findById(settings.active_library_id);
            m != nullptr && m->config.enabled) {
            select_managed_library(settings.active_library_id);
            return;
        }
    }

    const auto* current = library_screen.manager.findById(library_screen.selected_library_id);
    if (current != nullptr && current->config.enabled) {
        return;
    }
    for (const auto& m : library_screen.manager.libraries()) {
        if (m.config.enabled) {
            select_managed_library(m.config.libraryId);
            return;
        }
    }
    select_managed_library("");
}

void GuiSessionState::sync_configured_libraries_to_settings(AppSettings& settings) const {
    std::vector<ConfiguredLibrary> list;
    const auto configs = library_screen.manager.exportConfigs();
    list.reserve(configs.size());
    for (const auto& cfg : configs) {
        list.push_back(ConfiguredLibrary{
            .library_id = cfg.libraryId,
            .type = cfg.type,
            .path = cfg.path,
            .display_name = cfg.displayName,
            .enabled = cfg.enabled,
            .import_enabled = cfg.importEnabled,
        });
    }
    settings.libraries = std::move(list);
    settings.active_library_id = library_screen.selected_library_id;
}

void GuiSessionState::load_persistent_state() {
    persistent = load_ui_state(default_ui_state_path());
}

void GuiSessionState::save_persistent_state() const {
    save_ui_state(default_ui_state_path(), persistent);
}

void GuiSessionState::persist_playback_position() {
    PersistentUiState st = load_ui_state(default_ui_state_path());
    if (model.has_real_source()) {
        st.last_source_path = model.source_path();
        st.last_source_is_device = model.source_is_device();
        st.last_track = std::max(1, model.current_track_number());
        st.last_position_seconds = std::max(0.0, model.track_elapsed_seconds());
    } else if (!model.has_disc()) {
        st.last_source_path.clear();
        st.last_source_is_device = false;
        st.last_track = 1;
        st.last_position_seconds = 0.0;
    }
    save_ui_state(default_ui_state_path(), st);
    persistent = st;
}

} // namespace mycds::gui
