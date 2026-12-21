#pragma once

#include <optional>
#include <string>

#include "gui/cd_display_model.h"

namespace mycds::gui {

struct GuiAppOptions {
    std::optional<std::string> cli_source_path{};
    bool cli_source_is_device{false};
    bool cli_source_type_explicit{false};
    bool force_stopped{false};
    std::string audio_driver{};
    std::optional<int> cli_track{};
    std::optional<double> cli_seek_seconds{};
};

/// Owns the SDL3/OpenGL lifecycle, dynamic VSync/idle sleep pacing, borderless window
/// interaction, FontManager, and GuiSessionState.
class GuiApplication {
public:
    explicit GuiApplication(GuiAppOptions options);
    ~GuiApplication() = default;

    GuiApplication(const GuiApplication&) = delete;
    GuiApplication& operator=(const GuiApplication&) = delete;

    [[nodiscard]] int run();

private:
    GuiAppOptions options_{};
};

} // namespace mycds::gui
