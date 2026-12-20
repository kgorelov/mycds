#include "cd_volume_meter_widget.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "cd_brushed_metal.h"
#include "cd_ui_style.h"

namespace mycds::gui {

namespace {

constexpr int kTotalSegments = 24;
constexpr int kGreenSegments = 14;  // 0 .. 13
constexpr int kYellowSegments = 5;  // 14 .. 18
// Red segments: 19 .. 23 (5 segments)

enum class LedColorType {
    Green,
    Yellow,
    Red
};

LedColorType GetSegmentColor(int index) {
    if (index < kGreenSegments) {
        return LedColorType::Green;
    }
    if (index < kGreenSegments + kYellowSegments) {
        return LedColorType::Yellow;
    }
    return LedColorType::Red;
}

const GlowColor& LedGlowForType(const DisplayTokens& disp, LedColorType col_type) {
    switch (col_type) {
        case LedColorType::Green:
            return disp.vu_green;
        case LedColorType::Yellow:
            return disp.vu_yellow;
        case LedColorType::Red:
            return disp.vu_red;
    }
    return disp.vu_green;
}

void DrawSquareLed(ImDrawList* draw_list, ImVec2 pos, float size,
                   LedColorType col_type, bool is_lit, const DisplayTokens& disp) {
    const ImVec2 max_pt(pos.x + size, pos.y + size);
    const GlowColor& glow = LedGlowForType(disp, col_type);

    if (is_lit) {
        // Dark well recess
        draw_list->AddRectFilled(pos, max_pt, disp.vu_led_well, 1.0f);

        // Outer halo glow
        draw_list->AddRect(ImVec2(pos.x - 2.5f, pos.y - 2.5f),
                           ImVec2(max_pt.x + 2.5f, max_pt.y + 2.5f),
                           glow.lit_glow, 2.0f, 0, 2.5f);

        // Core lit square LED
        draw_list->AddRectFilled(pos, max_pt, glow.lit_core, 1.0f);

        // Glossy lens highlight (upper third bar)
        draw_list->AddRectFilled(ImVec2(pos.x + 2.0f, pos.y + 2.0f),
                                 ImVec2(max_pt.x - 2.0f, pos.y + 5.0f),
                                 glow.lit_highlight, 0.5f);
    } else {
        draw_list->AddRectFilled(pos, max_pt, glow.unlit, 1.0f);
        draw_list->AddRect(pos, max_pt, disp.vu_led_unlit_border, 1.0f, 0, 1.0f);
    }
}

} // namespace

void RenderCdVolumeMeter(const CdDisplayModel& model, const ImVec2& user_size) {
    const UiTheme& theme = GetActiveUiTheme();
    const auto& disp = theme.display;
    ImDrawList* draw_list = ImGui::GetWindowDrawList();

    const float widget_width = (user_size.x >= 680.0f) ? user_size.x : 680.0f;
    const float widget_height = (user_size.y > 0.0f) ? user_size.y : 90.0f;

    const ImVec2 screen_pos = ImGui::GetCursorScreenPos();
    const ImVec2 display_end(screen_pos.x + widget_width, screen_pos.y + widget_height);

    // Reserve layout space in ImGui
    ImGui::Dummy(ImVec2(widget_width, widget_height));

    // Outer Chassis Frame
    GetBrushedMetal().RenderPanelChassis(draw_list, screen_pos, display_end, theme, 8.0f);

    // Corner screw accents
    DrawChassisScrew(draw_list, ImVec2(screen_pos.x + 10.0f, screen_pos.y + 10.0f), theme);
    DrawChassisScrew(draw_list, ImVec2(display_end.x - 10.0f, screen_pos.y + 10.0f), theme);
    DrawChassisScrew(draw_list, ImVec2(screen_pos.x + 10.0f, display_end.y - 10.0f), theme);
    DrawChassisScrew(draw_list, ImVec2(display_end.x - 10.0f, display_end.y - 10.0f), theme);

    // Inner Smoked Glass Window
    const ImVec2 glass_min(screen_pos.x + 22.0f, screen_pos.y + 8.0f);
    const ImVec2 glass_max(display_end.x - 22.0f, display_end.y - 8.0f);
    const float glass_h = glass_max.y - glass_min.y;

    draw_list->AddRectFilled(glass_min, glass_max, disp.glass_bg, 5.0f);
    draw_list->AddRect(glass_min, glass_max, disp.glass_bezel, 5.0f, 0, 2.0f);
    draw_list->AddLine(ImVec2(glass_min.x + 1.0f, glass_max.y),
                       ImVec2(glass_max.x - 1.0f, glass_max.y),
                       disp.glass_bottom_highlight, 1.0f);

    // Glass glare reflection
    draw_list->AddRectFilledMultiColor(
        glass_min,
        ImVec2(glass_max.x, glass_min.y + glass_h * 0.40f),
        disp.glass_glare_top_left,
        disp.glass_glare_top_right,
        0,
        0
    );

    // LED Layout geometry
    constexpr float kLedSize = 17.0f;
    constexpr float kLedGap  = 4.0f;
    constexpr float kLedRowW = kTotalSegments * kLedSize + (kTotalSegments - 1) * kLedGap; // ~500px

    const float led_start_x = glass_min.x + 52.0f;
    const float scale_y     = glass_min.y + 6.0f;
    const float row_y_left  = glass_min.y + 24.0f;
    const float row_y_right = glass_min.y + 48.0f;

    // Header Title (Top-Left)
    draw_list->AddText(ImVec2(glass_min.x + 8.0f, scale_y),
                       disp.muted_text, "LEVEL");

    // Scale Markings & Ticks above the LEDs
    struct ScalePoint {
        int segment;
        const char* label;
        bool is_ref_zero;
    };

    constexpr ScalePoint kScalePoints[] = {
        {0,  "-30", false},
        {3,  "-20", false},
        {6,  "-14", false},
        {9,  "-8",  false},
        {12, "-4",  false},
        {14, "-2",  false},
        {16, "-1",  false},
        {18, "0",   true},
        {20, "+2",  false},
        {22, "+4",  false},
        {23, "+6",  false}
    };

    for (const auto& sp : kScalePoints) {
        const float seg_x = led_start_x + sp.segment * (kLedSize + kLedGap);
        const float center_x = seg_x + kLedSize * 0.5f;

        const LedColorType col_type = GetSegmentColor(sp.segment);
        ImU32 tick_col = disp.vu_scale_tick_normal;
        ImU32 text_col = disp.vu_scale_text_normal;

        if (sp.is_ref_zero) {
            tick_col = disp.primary_segment.lit_core;
            text_col = disp.primary_segment.lit_core;
        } else if (col_type == LedColorType::Yellow) {
            tick_col = disp.vu_scale_tick_warn;
            text_col = disp.vu_scale_text_warn;
        } else if (col_type == LedColorType::Red) {
            tick_col = disp.vu_scale_tick_clip;
            text_col = disp.vu_scale_text_clip;
        }

        // Tick mark
        const float tick_len = sp.is_ref_zero ? 4.5f : 3.0f;
        draw_list->AddLine(ImVec2(center_x, row_y_left - 2.0f - tick_len),
                           ImVec2(center_x, row_y_left - 2.0f),
                           tick_col, sp.is_ref_zero ? 1.5f : 1.0f);

        // Text label
        const ImVec2 txt_size = ImGui::CalcTextSize(sp.label);
        draw_list->AddText(ImVec2(center_x - txt_size.x * 0.5f, scale_y),
                           text_col, sp.label);
    }

    // "dB" unit label
    draw_list->AddText(ImVec2(led_start_x + kLedRowW + 6.0f, scale_y),
                       disp.header_text, "dB");

    // Channel Badges (CH-L and CH-R)
    auto draw_channel_badge = [&](ImVec2 pos, const char* label) {
        const ImVec2 badge_max(pos.x + 32.0f, pos.y + kLedSize);
        draw_list->AddRectFilled(pos, badge_max, disp.vu_badge_bg, 3.0f);
        draw_list->AddRect(pos, badge_max, disp.vu_badge_border, 3.0f, 0, 1.0f);

        const ImVec2 txt_sz = ImGui::CalcTextSize(label);
        const ImVec2 txt_pos(pos.x + (32.0f - txt_sz.x) * 0.5f,
                             pos.y + (kLedSize - txt_sz.y) * 0.5f);
        draw_list->AddText(txt_pos, disp.header_text, label);
    };

    draw_channel_badge(ImVec2(glass_min.x + 12.0f, row_y_left), "L");
    draw_channel_badge(ImVec2(glass_min.x + 12.0f, row_y_right), "R");

    // Determine lit segments based on model state
    const bool is_playing = model.is_playing();

    int lit_left = 0;
    int lit_right = 0;
    int peak_left_idx = -1;
    int peak_right_idx = -1;

    if (is_playing) {
        const double l_val = model.left_level();
        const double r_val = model.right_level();
        const double l_pk  = model.left_peak();
        const double r_pk  = model.right_peak();

        lit_left = std::clamp(static_cast<int>(std::round(l_val * kTotalSegments)), 0, kTotalSegments);
        lit_right = std::clamp(static_cast<int>(std::round(r_val * kTotalSegments)), 0, kTotalSegments);

        if (l_pk > 0.02) {
            peak_left_idx = std::clamp(static_cast<int>(std::round(l_pk * (kTotalSegments - 1))),
                                       0, kTotalSegments - 1);
        }
        if (r_pk > 0.02) {
            peak_right_idx = std::clamp(static_cast<int>(std::round(r_pk * (kTotalSegments - 1))),
                                        0, kTotalSegments - 1);
        }
    }

    // Render Left Channel Square LEDs
    for (int i = 0; i < kTotalSegments; ++i) {
        const ImVec2 led_pos(led_start_x + i * (kLedSize + kLedGap), row_y_left);
        const LedColorType col = GetSegmentColor(i);
        DrawSquareLed(draw_list, led_pos, kLedSize, col, (i < lit_left) || (i == peak_left_idx), disp);
    }

    // Render Right Channel Square LEDs
    for (int i = 0; i < kTotalSegments; ++i) {
        const ImVec2 led_pos(led_start_x + i * (kLedSize + kLedGap), row_y_right);
        const LedColorType col = GetSegmentColor(i);
        DrawSquareLed(draw_list, led_pos, kLedSize, col, (i < lit_right) || (i == peak_right_idx), disp);
    }

    // Peak Overload Indicators (PEAK L and PEAK R) on the right side
    const float peak_box_x = led_start_x + kLedRowW + 30.0f;
    const float peak_box_w = 48.0f;

    auto draw_peak_indicator = [&](float y_pos, bool is_peak_active, const char* label) {
        const ImVec2 box_min(peak_box_x, y_pos);
        const ImVec2 box_max(peak_box_x + peak_box_w, y_pos + kLedSize);
        const ImVec2 sz = ImGui::CalcTextSize(label);
        const ImVec2 txt_pos(box_min.x + (peak_box_w - sz.x) * 0.5f,
                             box_min.y + (kLedSize - sz.y) * 0.5f);

        if (is_peak_active) {
            draw_list->AddRect(ImVec2(box_min.x - 2.0f, box_min.y - 2.0f),
                               ImVec2(box_max.x + 2.0f, box_max.y + 2.0f),
                               disp.status_error.lit_glow, 3.0f, 0, 2.0f);
            draw_list->AddRectFilled(box_min, box_max, disp.status_error.lit_core, 2.0f);
            draw_list->AddRect(box_min, box_max, disp.vu_peak_active_border, 2.0f, 0, 1.0f);
            draw_list->AddText(txt_pos, disp.vu_peak_active_text, label);
        } else {
            draw_list->AddRectFilled(box_min, box_max, disp.vu_peak_unlit_bg, 2.0f);
            draw_list->AddRect(box_min, box_max, disp.vu_peak_unlit_border, 2.0f, 0, 1.0f);
            draw_list->AddText(txt_pos, disp.vu_peak_unlit_text, label);
        }
    };

    const bool l_clip = is_playing && (lit_left >= (kTotalSegments - 1) || peak_left_idx >= (kTotalSegments - 1));
    const bool r_clip = is_playing && (lit_right >= (kTotalSegments - 1) || peak_right_idx >= (kTotalSegments - 1));

    draw_peak_indicator(row_y_left, l_clip, "PEAK");
    draw_peak_indicator(row_y_right, r_clip, "PEAK");

    // Restore cursor position directly beneath the volume meter widget
    ImGui::SetCursorScreenPos(ImVec2(screen_pos.x, display_end.y + 12.0f));
}

} // namespace mycds::gui
