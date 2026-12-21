#pragma once

#include <string_view>

#include "gui/cd_display_model.h"
#include "gui/cd_layout.h"
#include "gui/state/gui_session_state.h"
#include "gui/theme/ui_theme.h"
#include "imgui.h"

namespace mycds::gui {

struct UiEngineDescriptor {
    std::string_view id;
    std::string_view display_name;
    std::string_view description;
};

struct UiFrameContext {
    const UiTheme& theme;
    ImVec2 viewport_pos{};
    ImVec2 viewport_size{};
    bool borderless_window{false};
    bool window_maximized{false};
    double delta_time_seconds{0.0};
};

/// Contract for a pluggable UI engine responsible for layout geometry, window constraints,
/// GPU caches, widget composition, and frame rendering. Themes supply declarative color
/// and surface parameters via UiTheme.
class IUiEngine {
public:
    virtual ~IUiEngine() = default;

    [[nodiscard]] virtual UiEngineDescriptor descriptor() const noexcept = 0;

    /// Lifecycle hooks for OpenGL textures / FBO caches owned by the engine.
    virtual bool initialize_gl_resources() = 0;
    virtual void shutdown_gl_resources() noexcept = 0;
    virtual void on_window_resized(int pixel_width, int pixel_height) = 0;
    virtual void on_theme_changed(const UiTheme& theme) = 0;

    /// Engine-defined window sizing and borderless resize constraints.
    [[nodiscard]] virtual WindowLayoutGeometry compute_window_geometry(
        LayoutMode layout_mode,
        float item_spacing_y) const = 0;

    /// Idle-loop wakeup hint in milliseconds (e.g. time until next colon blink toggle).
    [[nodiscard]] virtual int compute_idle_wait_timeout_ms(
        const GuiSessionState& state) const noexcept = 0;

    /// Renders the entire client area (background, player view or eject menu, borderless grip).
    virtual void render(GuiSessionState& state, const UiFrameContext& frame) = 0;
};

} // namespace mycds::gui
