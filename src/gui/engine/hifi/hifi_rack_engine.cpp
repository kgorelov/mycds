#include "gui/engine/hifi/hifi_rack_engine.h"

#include <algorithm>
#include <cmath>

#include "gui/cd_controls_widget.h"
#include "gui/cd_cover_widget.h"
#include "gui/cd_display_widget.h"
#include "gui/cd_eject_menu_widget.h"
#include "gui/cd_playlist_widget.h"
#include "gui/cd_ui_style.h"
#include "gui/cd_volume_meter_widget.h"
#include "library/disc_enrichment.hpp"

namespace mycds::gui {

namespace {

void draw_borderless_resize_grip(ImDrawList* draw_list,
                                 const ImVec2& pos,
                                 const ImVec2& size,
                                 const UiTheme& theme) {
    const float right = pos.x + size.x;
    const float bottom = pos.y + size.y;
    for (int i = 0; i < 3; ++i) {
        const float offset = 4.0f + static_cast<float>(i) * 4.5f;
        draw_list->AddLine(
            ImVec2(right - offset - 2.0f, bottom - 2.0f),
            ImVec2(right - 2.0f, bottom - offset - 2.0f),
            theme.chassis.resize_grip_dark, 1.0f);
        draw_list->AddLine(
            ImVec2(right - offset - 1.0f, bottom - 2.0f),
            ImVec2(right - 2.0f, bottom - offset - 1.0f),
            theme.chassis.resize_grip_light, 1.0f);
    }
}

class ScopedBrushedMetalContext {
public:
    explicit ScopedBrushedMetalContext(const CdBrushedMetal* metal)
        : prev_(GetActiveBrushedMetal()) {
        SetActiveBrushedMetal(metal);
    }
    ~ScopedBrushedMetalContext() {
        SetActiveBrushedMetal(prev_);
    }

    ScopedBrushedMetalContext(const ScopedBrushedMetalContext&) = delete;
    ScopedBrushedMetalContext& operator=(const ScopedBrushedMetalContext&) = delete;

private:
    const CdBrushedMetal* prev_{nullptr};
};

} // namespace

UiEngineDescriptor HiFiRackEngine::descriptor() const noexcept {
    return UiEngineDescriptor{
        .id = "hifi_rack",
        .display_name = "Hi-Fi Component Rack",
        .description = "Brushed-metal faceplate with 7-segment display, 24-LED VU meter, and rotary knobs.",
    };
}

bool HiFiRackEngine::initialize_gl_resources() {
    return brushed_metal_.Initialize(
        CdBrushedMetal::kDefaultTileSizeWidth,
        CdBrushedMetal::kDefaultTileSizeHeight);
}

void HiFiRackEngine::shutdown_gl_resources() noexcept {
    brushed_metal_.Shutdown();
}

void HiFiRackEngine::on_window_resized(int /*pixel_width*/, int /*pixel_height*/) {
    brushed_metal_.InvalidateCache();
}

void HiFiRackEngine::on_theme_changed(const UiTheme& theme) {
    last_theme_id_ = theme.id;
    last_theme_revision_ = theme.revision;
    brushed_metal_.SetMaterialParams(theme.chassis.metal, theme.chassis.window_clear_color);
    brushed_metal_.InvalidateCache();
}

WindowLayoutGeometry HiFiRackEngine::compute_window_geometry(
    LayoutMode layout_mode,
    float item_spacing_y) const {
    return compute_window_layout_geometry(layout_mode, item_spacing_y);
}

int HiFiRackEngine::compute_idle_wait_timeout_ms(const GuiSessionState& state) const noexcept {
    const double uptime = state.model.uptime_seconds();
    const double phase = std::fmod(uptime, 1.0);
    const double time_to_next_blink = (phase < 0.5) ? (0.5 - phase) : (1.0 - phase);
    int wait_ms = static_cast<int>(std::ceil(time_to_next_blink * 1000.0)) + 10;
    return std::clamp(wait_ms, 10, 500);
}

void HiFiRackEngine::render(GuiSessionState& state, const UiFrameContext& frame) {
    if (last_theme_id_ != frame.theme.id || last_theme_revision_ != frame.theme.revision) {
        on_theme_changed(frame.theme);
    }

    ScopedBrushedMetalContext metal_scope(&brushed_metal_);
    const UiTheme* prev_theme = &GetActiveUiTheme();
    SetActiveUiTheme(&frame.theme);

    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    brushed_metal_.RenderBackground(
        draw_list,
        frame.viewport_pos,
        frame.viewport_size,
        frame.theme);

    if (state.model.is_eject_menu_open()) {
        RenderEjectMenu(state, frame.theme, ImGui::GetContentRegionAvail());
    } else {
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const LayoutPlan plan = compute_layout_plan(
            origin.x, origin.y, avail.x, avail.y,
            state.model.app_settings(), ImGui::GetStyle().ItemSpacing.y);

        ImGui::SetCursorScreenPos(ImVec2(plan.display_rect.x, plan.display_rect.y));
        RenderCdDisplay(state.model, ImVec2(plan.display_rect.width, plan.display_rect.height));

        ImGui::SetCursorScreenPos(ImVec2(plan.meter_rect.x, plan.meter_rect.y));
        RenderCdVolumeMeter(state.model, ImVec2(plan.meter_rect.width, plan.meter_rect.height));

        ImGui::SetCursorScreenPos(ImVec2(plan.controls_rect.x, plan.controls_rect.y));
        RecordButtonCallbacks rec_cb{};
        rec_cb.enabled = state.can_record_current_disc(&rec_cb.tooltip);
        rec_cb.on_press = [&state]() {
            (void)state.start_record_import(state.model.source_path(), false);
        };
        rec_cb.on_stop = [&state]() {
            state.cancel_record_import();
        };
        RenderCdControls(state.model, ImVec2(plan.controls_rect.width, plan.controls_rect.height),
                         &state.prev_seek, &state.next_seek, &rec_cb);

        if (plan.show_cover) {
            ImGui::SetCursorScreenPos(ImVec2(plan.cover_rect.x, plan.cover_rect.y));
            CachedTextureInfo cover_tex{};
            if (state.cached_enrichment_ && !state.cached_enrichment_toc_sig_.empty()) {
                for (const auto& art : state.cached_enrichment_->artworks) {
                    if (art.role == mycds::library::ArtworkRole::FrontCover && !art.data.empty()) {
                        const std::string key =
                            "enrich:" + state.cached_enrichment_toc_sig_ + ":" +
                            std::to_string(static_cast<int>(art.role)) + ":" +
                            std::to_string(art.index);
                        cover_tex = state.library_screen.artwork_textures.get_or_load_bytes(
                            key, art.data);
                        break;
                    }
                }
            }
            if (!cover_tex.valid() && !state.library_screen.active_disc_uid.empty()) {
                const mycds::library::ILibrary* art_lib = state.library_screen.active_library.get();
                const mycds::library::LibraryMetadataCache* art_cache = state.library_screen.active_cache.get();
                if (!art_lib) {
                    if (const auto* entry =
                            state.library_screen.catalog.find_by_disc_uid(state.library_screen.active_disc_uid);
                        entry != nullptr && !entry->libraryId.empty()) {
                        if (const auto* managed = state.library_screen.manager.findById(entry->libraryId)) {
                            art_lib = managed->library.get();
                            art_cache = managed->cache.get();
                        }
                    }
                }
                if (art_lib != nullptr) {
                    cover_tex = state.library_screen.artwork_textures.get_or_load(
                        art_lib,
                        art_cache,
                        state.library_screen.active_disc_uid,
                        mycds::library::ArtworkRole::FrontCover,
                        0,
                        mycds::library::ArtworkVariant::ThumbnailMedium);
                }
            }
            RenderCdCoverWidget(
                state.model,
                ImVec2(plan.cover_rect.width, plan.cover_rect.height),
                cover_tex.texture_id,
                cover_tex.width,
                cover_tex.height);
        }
        if (plan.show_playlist) {
            ImGui::SetCursorScreenPos(ImVec2(plan.playlist_rect.x, plan.playlist_rect.y));
            RenderCdPlaylist(state.model, ImVec2(plan.playlist_rect.width, plan.playlist_rect.height),
                             &state.playlist_dblclick_suppress_track);
        }
    }

    if (frame.borderless_window && !frame.window_maximized) {
        draw_borderless_resize_grip(draw_list, frame.viewport_pos, frame.viewport_size, frame.theme);
    }

    SetActiveUiTheme(prev_theme);
}

} // namespace mycds::gui
