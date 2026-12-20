#pragma once

#include <cstdint>
#include <string>

#include "gui/cd_brushed_metal.h"
#include "gui/engine/ui_engine.h"

namespace mycds::gui {

/// Default Hi-Fi component-rack UI engine owning the brushed-metal faceplate renderer,
/// FBO cache, layout planner, player deck widgets, and eject menu screens.
class HiFiRackEngine final : public IUiEngine {
public:
    HiFiRackEngine() = default;
    ~HiFiRackEngine() override = default;

    [[nodiscard]] UiEngineDescriptor descriptor() const noexcept override;

    bool initialize_gl_resources() override;
    void shutdown_gl_resources() noexcept override;
    void on_window_resized(int pixel_width, int pixel_height) override;
    void on_theme_changed(const UiTheme& theme) override;

    [[nodiscard]] WindowLayoutGeometry compute_window_geometry(
        LayoutMode layout_mode,
        float item_spacing_y) const override;

    [[nodiscard]] int compute_idle_wait_timeout_ms(
        const GuiSessionState& state) const noexcept override;

    void render(GuiSessionState& state, const UiFrameContext& frame) override;

    [[nodiscard]] const CdBrushedMetal& brushed_metal() const noexcept { return brushed_metal_; }

private:
    CdBrushedMetal brushed_metal_{};
    std::string last_theme_id_{};
    std::uint64_t last_theme_revision_{0};
};

} // namespace mycds::gui
