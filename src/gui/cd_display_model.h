#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "domain/disc_info.hpp"
#include "library/library.hpp"
#include "library/library_types.hpp"
#include "playback/playback_controller.hpp"

namespace mycds {
class CddbHttpTransport;
}

namespace mycds::gui {

enum class RepeatMode {
    Off,
    Disc,
    Track
};

enum class ConnectivityStatus {
    Connected,
    Disconnected
};

enum class CddbStatus {
    Inactive,
    Querying,
    Succeeded,
    Failed
};

enum class CloudStatus {
    Inactive,
    Fetching,
    Succeeded,
    Failed
};

enum class EjectMenuScreen {
    Cd,
    ImageFile,
    Library,
    DiskInfo,
    Settings,
    About
};

enum class LayoutMode {
    Dynamic,
    Horizontal,
    Vertical
};

enum class FileBrowserViewMode {
    List,
    Icons
};

enum class LibraryViewMode {
    List,
    Covers
};

enum class AppTheme {
    Dark,
    Light
};

enum class AppFont {
    Default,
    RobotoMedium,
    DroidSans,
    Cousine,
    Karla,
    PixelOperator
};

enum class AppFontSize {
    Small,
    Normal,
    Medium,
    Large,
    ExtraLarge
};

inline constexpr int kMinUiScalePercent = 80;
inline constexpr int kMaxUiScalePercent = 120;
inline constexpr int kDefaultUiScalePercent = 100;
inline constexpr int kUiScaleStepPercent = 10;

/// Clamps UI scale percent to [80, 120] and snaps to the nearest multiple of 10.
[[nodiscard]] constexpr int normalize_ui_scale_percent(int percent) noexcept {
    if (percent <= kMinUiScalePercent) {
        return kMinUiScalePercent;
    }
    if (percent >= kMaxUiScalePercent) {
        return kMaxUiScalePercent;
    }
    const int offset = percent - kMinUiScalePercent;
    const int rounded_steps = (offset + (kUiScaleStepPercent / 2)) / kUiScaleStepPercent;
    return kMinUiScalePercent + rounded_steps * kUiScaleStepPercent;
}

/// Converts a UI scale percent into a normalized floating-point factor (0.8f .. 1.2f).
[[nodiscard]] constexpr float ui_scale_factor(int percent) noexcept {
    return static_cast<float>(normalize_ui_scale_percent(percent)) * 0.01f;
}

struct TrackInfo {
    int number{1};
    int duration_seconds{222};
    std::string title;
};

struct VolumeLevels {
    double left{0.0};
    double right{0.0};
    double left_peak{0.0};
    double right_peak{0.0};
};

struct ConfiguredLibrary {
    std::string library_id{};
    mycds::library::LibraryType type{mycds::library::LibraryType::LocalFilesystem};
    std::string path{};
    std::string display_name{};
    bool enabled{true};
    bool import_enabled{false};
};

struct LibraryQueueItem {
    std::string library_id{};
    std::string disc_uid{};
    int track_number{1};
    std::string title{};
    std::string performer{};
    std::string album{};
    int duration_seconds{0};
};

struct AppSettings {
    bool play_when_started{true};
    bool auto_play_on_disc_load{true};
    LayoutMode layout_mode{LayoutMode::Dynamic};
    bool show_playlist{true};
    bool show_cd_cover{true};
    bool borderless_window{false};
    std::string ui_engine{"hifi_rack"};
    std::string theme_id{"dark"};
    AppTheme theme{AppTheme::Dark};
    AppFont font{AppFont::Default};
    AppFontSize font_size{AppFontSize::Normal};
    int ui_scale_percent{kDefaultUiScalePercent};
    FileBrowserViewMode file_browser_view{FileBrowserViewMode::List};
    LibraryViewMode library_view{LibraryViewMode::List};
    // std::nullopt means "not configured yet" (keep default sample library on first launch);
    // an engaged empty vector means the user explicitly removed all libraries.
    std::optional<std::vector<ConfiguredLibrary>> libraries{};
    std::string active_library_id{};
};

struct AsyncOpenRequest {
    std::string path{};
    bool is_device{false};
    bool auto_play{true};
    std::optional<int> initial_track{};
    std::optional<double> initial_seek_seconds{};
    bool seek_is_disc_global{false};
};

class CdDisplayModel {
public:
    CdDisplayModel();
    explicit CdDisplayModel(mycds::PlaybackControllerConfig controller_config);
    ~CdDisplayModel();

    CdDisplayModel(const CdDisplayModel&) = delete;
    CdDisplayModel& operator=(const CdDisplayModel&) = delete;

    void set_playback_controller_config(const mycds::PlaybackControllerConfig& config);

    bool open_disc_source(
        std::unique_ptr<mycds::DiscSource> source,
        std::string* out_error = nullptr);
    void open_source_async(const AsyncOpenRequest& request);
    void open_library_disc_async(
        std::shared_ptr<mycds::library::ILibrary> library,
        std::string disc_uid,
        std::optional<int> initial_track = std::nullopt,
        bool auto_play = true);

    void load_playlist_queue(
        std::shared_ptr<mycds::library::ILibrary> library,
        const mycds::library::Playlist& playlist,
        bool auto_play = true);
    void clear_playlist_queue() noexcept;
    [[nodiscard]] bool has_active_queue() const noexcept { return !queue_items_.empty(); }
    [[nodiscard]] const std::vector<LibraryQueueItem>& active_queue() const noexcept { return queue_items_; }
    [[nodiscard]] std::size_t active_queue_index() const noexcept { return queue_index_; }
    bool advance_queue_next();

    void eject_disc() noexcept;
    void clear_disc() noexcept;

    [[nodiscard]] bool has_disc() const noexcept;
    [[nodiscard]] bool has_real_source() const noexcept;
    [[nodiscard]] bool is_loading_disc() const noexcept;
    [[nodiscard]] const std::string& loading_source_path() const noexcept;
    [[nodiscard]] const std::string& playback_error() const noexcept;
    [[nodiscard]] const std::string& source_path() const noexcept;
    [[nodiscard]] bool source_is_device() const noexcept;
    [[nodiscard]] const mycds::DiscLayout& disc_layout() const noexcept { return disc_layout_; }

    void update(double delta_time_seconds);

    void play();
    void pause();
    void stop();
    void toggle_play_pause();

    void seek_forward(double seconds);
    void seek_backward(double seconds);
    void seek_to_track_fraction(double fraction);
    void seek_to_track_and_seconds(int track_number, double seconds);
    void seek_to_disc_seconds(double seconds);

    void start_recording();
    void stop_recording();
    void start_recording_external();
    void set_recording_progress(double fraction);
    void finish_recording_external();
    [[nodiscard]] bool is_recording() const;
    [[nodiscard]] bool is_recording_external() const noexcept;

    void toggle_shuffle();
    void toggle_repeat();
    void set_repeat_mode(RepeatMode mode);

    void next_track();
    void prev_track();
    void jump_to_track(int track_number);
    void play_track(int track_number);

    void set_volume(double vol);
    [[nodiscard]] double volume() const;

    void set_balance(double bal);
    [[nodiscard]] double balance() const;

    void open_eject_menu();
    void close_eject_menu();
    [[nodiscard]] bool is_eject_menu_open() const;

    void set_active_eject_screen(EjectMenuScreen screen);
    [[nodiscard]] EjectMenuScreen active_eject_screen() const;

    void set_app_settings(const AppSettings& settings);
    [[nodiscard]] const AppSettings& app_settings() const;
    void set_play_when_started(bool enabled);
    void set_auto_play_on_disc_load(bool enabled);

    void load_disc(const std::string& album_title, const std::vector<TrackInfo>& tracks);
    void load_disc(const std::string& artist_name, const std::string& album_title, const std::vector<TrackInfo>& tracks);
    [[nodiscard]] const std::string& artist_name() const;
    [[nodiscard]] const std::string& album_title() const;
    void set_artist_name(const std::string& artist);
    void set_album_title(const std::string& title);
    [[nodiscard]] bool has_cddb_data() const;
    void set_has_cddb_data(bool has_data);

    void set_connectivity(ConnectivityStatus status);
    void toggle_connectivity();

    [[nodiscard]] bool is_playing() const;
    [[nodiscard]] RepeatMode repeat_mode() const;
    [[nodiscard]] bool is_shuffle() const;
    [[nodiscard]] ConnectivityStatus connectivity_status() const;

    [[nodiscard]] int current_track_number() const;
    [[nodiscard]] int total_tracks() const;
    [[nodiscard]] size_t current_track_index() const;
    [[nodiscard]] const std::vector<TrackInfo>& tracks() const;
    [[nodiscard]] std::string track_display_title(size_t track_index) const;

    [[nodiscard]] double track_elapsed_seconds() const;
    [[nodiscard]] int track_duration_seconds() const;
    [[nodiscard]] int elapsed_minutes() const;
    [[nodiscard]] int elapsed_seconds() const;

    [[nodiscard]] double uptime_seconds() const;
    [[nodiscard]] bool is_cloud_active() const;
    [[nodiscard]] CloudStatus cloud_status() const noexcept;
    void set_cloud_status(CloudStatus status) noexcept;
    void apply_enrichment_metadata(
        const mycds::DiscMetadata& disc_meta,
        const std::vector<mycds::TrackMetadata>& track_meta);
    [[nodiscard]] bool is_cddb_active() const;
    [[nodiscard]] CddbStatus cddb_status() const;
    void retry_cddb_lookup();
    void set_cddb_transport(std::shared_ptr<mycds::CddbHttpTransport> transport);

    [[nodiscard]] VolumeLevels volume_levels() const;
    [[nodiscard]] double left_level() const;
    [[nodiscard]] double right_level() const;
    [[nodiscard]] double left_peak() const;
    [[nodiscard]] double right_peak() const;
    void reset_volume_levels();

private:
    std::string artist_name_{"Pink Floyd"};
    std::string album_title_{"The Dark Side of the Moon"};
    bool has_cddb_data_{true};
    std::vector<TrackInfo> tracks_;
    size_t current_track_index_{0};
    double track_elapsed_seconds_{0.0};
    double uptime_seconds_{0.0};
    bool playing_{true};
    bool recording_{false};
    bool recording_external_{false};
    bool shuffle_{false};
    RepeatMode repeat_mode_{RepeatMode::Off};
    ConnectivityStatus connectivity_{ConnectivityStatus::Connected};
    double volume_{0.8};
    double balance_{0.0};
    bool eject_menu_open_{false};
    EjectMenuScreen active_eject_screen_{EjectMenuScreen::Cd};
    AppSettings app_settings_{};
    VolumeLevels volume_levels_{};
    double left_peak_timer_{0.0};
    double right_peak_timer_{0.0};

    mycds::PlaybackControllerConfig controller_config_{};
    std::unique_ptr<mycds::PlaybackController> controller_{};
    mycds::DiscLayout disc_layout_{};
    bool has_real_source_{false};
    std::string playback_error_{};

    // Coalesced seeking state for smooth arrow-key / long-press scrubbing
    bool pending_seek_active_{false};
    bool pending_seek_was_playing_{false};
    std::int64_t pending_seek_lba_{0};
    int pending_seek_idle_frames_{0};

    // Asynchronous CDDB lookup state
    struct AsyncCddbResult;
    CddbStatus cddb_status_{CddbStatus::Inactive};
    CloudStatus cloud_status_{CloudStatus::Inactive};
    std::shared_ptr<mycds::CddbHttpTransport> cddb_transport_{};
    std::mutex cddb_mutex_{};
    std::thread cddb_thread_{};
    std::atomic<std::uint64_t> cddb_generation_{0};
    std::unique_ptr<AsyncCddbResult> cddb_result_{};

    // Asynchronous source open state
    struct AsyncOpenResult;
    bool loading_disc_{false};
    std::string loading_source_path_{};
    std::mutex open_mutex_{};
    std::thread open_thread_{};
    std::atomic<std::uint64_t> open_generation_{0};
    std::unique_ptr<AsyncOpenResult> open_result_{};

    // Cross-disc library playlist queue state
    std::shared_ptr<mycds::library::ILibrary> queue_library_{};
    std::vector<LibraryQueueItem> queue_items_{};
    std::size_t queue_index_{0};
    bool queue_waiting_for_open_{false};

    void apply_layout_metadata();
    void start_async_cddb_lookup();
    void cancel_async_cddb_lookup() noexcept;
    void poll_async_cddb_lookup();
    void cancel_async_open() noexcept;
    void poll_async_open();
    void update_vu_ballistics(double target_left, double target_right, double dt);
    [[nodiscard]] int first_playable_track_number() const noexcept;
    [[nodiscard]] int pick_random_playable_track() const noexcept;
    [[nodiscard]] bool is_playable_track_index(size_t index) const noexcept;
};

} // namespace mycds::gui
