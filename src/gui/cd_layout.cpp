#include "cd_layout.h"

#include <algorithm>
#include <cmath>

namespace mycds::gui {

float compute_deck_height(float item_spacing_y) {
    const float spacing = std::max(0.0f, item_spacing_y);
    return LayoutConstants::kDisplayHeight +
           LayoutConstants::kMeterHeight +
           LayoutConstants::kControlsHeight +
           2.0f * spacing;
}

int compute_min_window_width() {
    return static_cast<int>(std::ceil(
        LayoutConstants::kDeckWidth + 2.0f * LayoutConstants::kWindowPaddingX));
}

int compute_min_window_height(float item_spacing_y) {
    return static_cast<int>(std::ceil(
        compute_deck_height(item_spacing_y) + 2.0f * LayoutConstants::kWindowPaddingY));
}

WindowLayoutGeometry compute_window_layout_geometry(LayoutMode layout_mode, float item_spacing_y) {
    const int min_w = compute_min_window_width();
    const int min_h = compute_min_window_height(item_spacing_y);
    switch (layout_mode) {
        case LayoutMode::Horizontal:
            return WindowLayoutGeometry{
                .default_width = LayoutConstants::kDefaultHorizontalWidth,
                .default_height = min_h,
                .min_width = min_w,
                .min_height = min_h,
                .max_width = LayoutConstants::kUnconstrainedMaxSize,
                .max_height = min_h,
            };
        case LayoutMode::Vertical:
            return WindowLayoutGeometry{
                .default_width = min_w,
                .default_height = LayoutConstants::kDefaultVerticalHeight,
                .min_width = min_w,
                .min_height = min_h,
                .max_width = min_w,
                .max_height = LayoutConstants::kUnconstrainedMaxSize,
            };
        case LayoutMode::Dynamic:
        default:
            return WindowLayoutGeometry{
                .default_width = LayoutConstants::kDefaultHorizontalWidth,
                .default_height = min_h,
                .min_width = min_w,
                .min_height = min_h,
                .max_width = 0,
                .max_height = 0,
            };
    }
}

WindowLayoutGeometry scale_window_layout_geometry(const WindowLayoutGeometry& geom, float scale) {
    const float safe_scale = (scale > 0.0f) ? scale : 1.0f;
    WindowLayoutGeometry scaled;
    scaled.min_width = std::max(1, static_cast<int>(std::ceil(static_cast<float>(geom.min_width) * safe_scale)));
    scaled.min_height = std::max(1, static_cast<int>(std::ceil(static_cast<float>(geom.min_height) * safe_scale)));
    scaled.default_width = std::max(
        scaled.min_width,
        static_cast<int>(std::lround(static_cast<float>(geom.default_width) * safe_scale)));
    scaled.default_height = std::max(
        scaled.min_height,
        static_cast<int>(std::lround(static_cast<float>(geom.default_height) * safe_scale)));

    auto scale_max = [safe_scale](int max_val, int min_val, int scaled_min) {
        if (max_val == 0 || max_val == LayoutConstants::kUnconstrainedMaxSize) {
            return max_val;
        }
        if (max_val == min_val) {
            return scaled_min;
        }
        return std::max(scaled_min, static_cast<int>(std::lround(static_cast<float>(max_val) * safe_scale)));
    };

    scaled.max_width = scale_max(geom.max_width, geom.min_width, scaled.min_width);
    scaled.max_height = scale_max(geom.max_height, geom.min_height, scaled.min_height);
    return scaled;
}

LayoutPlan compute_layout_plan(
    float origin_x,
    float origin_y,
    float avail_width,
    float avail_height,
    const AppSettings& settings,
    float item_spacing_y) {
    LayoutPlan plan;
    const float spacing = std::max(0.0f, item_spacing_y);
    const float deck_h = compute_deck_height(spacing);

    // Mandatory widgets always stay visible at their fixed deck dimensions.
    plan.display_rect = LayoutRect{
        origin_x,
        origin_y,
        LayoutConstants::kDeckWidth,
        LayoutConstants::kDisplayHeight
    };
    plan.meter_rect = LayoutRect{
        origin_x,
        origin_y + LayoutConstants::kDisplayHeight + spacing,
        LayoutConstants::kDeckWidth,
        LayoutConstants::kMeterHeight
    };
    plan.controls_rect = LayoutRect{
        origin_x,
        plan.meter_rect.y + LayoutConstants::kMeterHeight + spacing,
        LayoutConstants::kDeckWidth,
        LayoutConstants::kControlsHeight
    };

    const float avail_playlist_w_horiz = avail_width - LayoutConstants::kDeckWidth - LayoutConstants::kColumnGap;
    const bool can_fit_horizontal_playlist =
        (avail_playlist_w_horiz >= LayoutConstants::kMinPlaylistWidth) &&
        (avail_height >= LayoutConstants::kMinPlaylistHeight);

    const float avail_playlist_h_vert = avail_height - deck_h - LayoutConstants::kRowGap;
    const bool can_fit_vertical_playlist =
        (avail_width >= LayoutConstants::kMinPlaylistWidth) &&
        (avail_playlist_h_vert >= LayoutConstants::kMinPlaylistHeight);

    switch (settings.layout_mode) {
        case LayoutMode::Horizontal:
            plan.resolved_layout = ResolvedLayout::Horizontal;
            break;
        case LayoutMode::Vertical:
            plan.resolved_layout = ResolvedLayout::Vertical;
            break;
        case LayoutMode::Dynamic:
        default:
            if (!settings.show_playlist) {
                plan.resolved_layout = ResolvedLayout::Horizontal;
            } else if (can_fit_horizontal_playlist) {
                plan.resolved_layout = ResolvedLayout::Horizontal;
            } else if (can_fit_vertical_playlist) {
                plan.resolved_layout = ResolvedLayout::Vertical;
            } else {
                plan.resolved_layout = ResolvedLayout::Horizontal;
            }
            break;
    }

    if (settings.show_playlist) {
        if (plan.resolved_layout == ResolvedLayout::Horizontal) {
            if (can_fit_horizontal_playlist) {
                plan.show_playlist = true;
                plan.playlist_rect = LayoutRect{
                    origin_x + LayoutConstants::kDeckWidth + LayoutConstants::kColumnGap,
                    origin_y,
                    avail_playlist_w_horiz,
                    std::max(avail_height, LayoutConstants::kMinPlaylistHeight)
                };
            }
        } else {
            if (can_fit_vertical_playlist) {
                plan.show_playlist = true;
                plan.playlist_rect = LayoutRect{
                    origin_x,
                    origin_y + deck_h + LayoutConstants::kRowGap,
                    LayoutConstants::kDeckWidth,
                    avail_playlist_h_vert
                };
            }
        }
    }

    if (settings.show_cd_cover && plan.resolved_layout == ResolvedLayout::Horizontal) {
        const float remaining_h = avail_height - deck_h - LayoutConstants::kRowGap;
        if (remaining_h >= LayoutConstants::kMinCoverHeight) {
            plan.show_cover = true;
            plan.cover_rect = LayoutRect{
                origin_x,
                origin_y + deck_h + LayoutConstants::kRowGap,
                LayoutConstants::kDeckWidth,
                remaining_h
            };
        }
    }

    return plan;
}

} // namespace mycds::gui
