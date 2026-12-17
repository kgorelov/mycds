#include "cd_display_widget.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "cd_brushed_metal.h"
#include "cd_ui_style.h"

namespace mycds::gui {

namespace {

// Palette constants
constexpr ImU32 kAmberLitCore = IM_COL32(255, 175, 20, 255);
constexpr ImU32 kAmberLitGlow = IM_COL32(255, 130, 0, 75);
constexpr ImU32 kAmberUnlit   = IM_COL32(46, 22, 6, 210);

constexpr ImU32 kGreenLitCore = IM_COL32(65, 255, 115, 255);
constexpr ImU32 kGreenLitGlow = IM_COL32(35, 210, 75, 75);
constexpr ImU32 kGreenUnlit   = IM_COL32(14, 42, 18, 220);

constexpr ImU32 kRedLitCore   = IM_COL32(255, 60, 50, 255);
constexpr ImU32 kRedLitGlow   = IM_COL32(230, 40, 30, 85);
constexpr ImU32 kRedUnlit     = IM_COL32(46, 14, 12, 210);

constexpr ImU32 kGlassBg      = IM_COL32(10, 8, 7, 255);
constexpr ImU32 kBezelDark    = IM_COL32(18, 18, 20, 255);
constexpr ImU32 kBezelLight   = IM_COL32(50, 50, 54, 255);
constexpr ImU32 kChassisFrame = IM_COL32(28, 28, 32, 255);

// 7-segment bitmasks (Bits: 0:A, 1:B, 2:C, 3:D, 4:E, 5:F, 6:G)
uint8_t GetSegmentMask(char c) {
    switch (c) {
        case '0': return 0x3F; // A, B, C, D, E, F
        case '1': return 0x06; // B, C
        case '2': return 0x5B; // A, B, D, E, G
        case '3': return 0x4F; // A, B, C, D, G
        case '4': return 0x66; // B, C, F, G
        case '5': return 0x6D; // A, C, D, F, G
        case '6': return 0x7D; // A, C, D, E, F, G
        case '7': return 0x07; // A, B, C
        case '8': return 0x7F; // A, B, C, D, E, F, G
        case '9': return 0x6F; // A, B, C, D, F, G
        case '-': return 0x40; // G
        default:  return 0x00;
    }
}

void DrawSlantedPoly(ImDrawList* draw_list, const ImVec2* pts, int count,
                     ImU32 fill_col, ImU32 glow_col, bool is_lit) {
    if (is_lit) {
        draw_list->AddPolyline(pts, count, glow_col, ImDrawFlags_Closed, 3.5f);
        draw_list->AddConvexPolyFilled(pts, count, fill_col);
    } else {
        draw_list->AddConvexPolyFilled(pts, count, fill_col);
    }
}

struct SegmentTemplate {
    ImVec2 pts[6];
    int count{0};
};

struct DigitTemplate {
    SegmentTemplate segments[7];
};

static const DigitTemplate kDefaultDigitTemplate = []() {
    DigitTemplate tmpl;
    constexpr float w = 40.0f;
    constexpr float h = 76.0f;
    constexpr float slant_factor = 0.08f;
    constexpr float t = w * 0.15f;
    constexpr float g = w * 0.04f;
    constexpr float b = t * 0.5f;
    constexpr float ym = h * 0.5f;

    auto slant = [&](float lx, float ly) -> ImVec2 {
        return ImVec2(lx + (h - ly) * slant_factor, ly);
    };

    // Segment A (Top)
    tmpl.segments[0].count = 4;
    tmpl.segments[0].pts[0] = slant(g + b, g);
    tmpl.segments[0].pts[1] = slant(w - g - b, g);
    tmpl.segments[0].pts[2] = slant(w - g - t, g + t);
    tmpl.segments[0].pts[3] = slant(g + t, g + t);

    // Segment B (Top-Right)
    tmpl.segments[1].count = 4;
    tmpl.segments[1].pts[0] = slant(w - g - t, g + t + b);
    tmpl.segments[1].pts[1] = slant(w - g, g + b);
    tmpl.segments[1].pts[2] = slant(w - g, ym - g * 0.5f - b);
    tmpl.segments[1].pts[3] = slant(w - g - t, ym - g * 0.5f - t * 0.5f);

    // Segment C (Bottom-Right)
    tmpl.segments[2].count = 4;
    tmpl.segments[2].pts[0] = slant(w - g - t, ym + g * 0.5f + t * 0.5f);
    tmpl.segments[2].pts[1] = slant(w - g, ym + g * 0.5f + b);
    tmpl.segments[2].pts[2] = slant(w - g, h - g - b);
    tmpl.segments[2].pts[3] = slant(w - g - t, h - g - t - b);

    // Segment D (Bottom)
    tmpl.segments[3].count = 4;
    tmpl.segments[3].pts[0] = slant(g + t, h - g - t);
    tmpl.segments[3].pts[1] = slant(w - g - t, h - g - t);
    tmpl.segments[3].pts[2] = slant(w - g - b, h - g);
    tmpl.segments[3].pts[3] = slant(g + b, h - g);

    // Segment E (Bottom-Left)
    tmpl.segments[4].count = 4;
    tmpl.segments[4].pts[0] = slant(g, ym + g * 0.5f + b);
    tmpl.segments[4].pts[1] = slant(g + t, ym + g * 0.5f + t * 0.5f);
    tmpl.segments[4].pts[2] = slant(g + t, h - g - t - b);
    tmpl.segments[4].pts[3] = slant(g, h - g - b);

    // Segment F (Top-Left)
    tmpl.segments[5].count = 4;
    tmpl.segments[5].pts[0] = slant(g, g + b);
    tmpl.segments[5].pts[1] = slant(g + t, g + t + b);
    tmpl.segments[5].pts[2] = slant(g + t, ym - g * 0.5f - t * 0.5f);
    tmpl.segments[5].pts[3] = slant(g, ym - g * 0.5f - b);

    // Segment G (Middle)
    tmpl.segments[6].count = 6;
    tmpl.segments[6].pts[0] = slant(g + b, ym);
    tmpl.segments[6].pts[1] = slant(g + t, ym - t * 0.5f);
    tmpl.segments[6].pts[2] = slant(w - g - t, ym - t * 0.5f);
    tmpl.segments[6].pts[3] = slant(w - g - b, ym);
    tmpl.segments[6].pts[4] = slant(w - g - t, ym + t * 0.5f);
    tmpl.segments[6].pts[5] = slant(g + t, ym + t * 0.5f);

    return tmpl;
}();

void DrawSevenSegmentDigit(ImDrawList* draw_list, ImVec2 origin, ImVec2 size,
                           char c, float slant_factor = 0.08f,
                           ImU32 lit_core = kAmberLitCore,
                           ImU32 lit_glow = kAmberLitGlow,
                           ImU32 unlit_col = kAmberUnlit) {
    const uint8_t mask = GetSegmentMask(c);

    // Fast-path: use precalculated template for standard 40x76 digit with 0.08 slant
    const bool is_default_size = (std::abs(size.x - 40.0f) < 0.001f &&
                                  std::abs(size.y - 76.0f) < 0.001f &&
                                  std::abs(slant_factor - 0.08f) < 0.001f);
    if (is_default_size) {
        ImVec2 pts[6];
        for (int s = 0; s < 7; ++s) {
            const bool lit = (mask & (1 << s)) != 0;
            const int count = kDefaultDigitTemplate.segments[s].count;
            for (int i = 0; i < count; ++i) {
                pts[i] = ImVec2(origin.x + kDefaultDigitTemplate.segments[s].pts[i].x,
                                origin.y + kDefaultDigitTemplate.segments[s].pts[i].y);
            }
            DrawSlantedPoly(draw_list, pts, count, lit ? lit_core : unlit_col, lit_glow, lit);
        }
        return;
    }

    const float w = size.x;
    const float h = size.y;
    const float t = w * 0.15f;
    const float g = w * 0.04f;
    const float b = t * 0.5f;
    const float ym = h * 0.5f;

    auto slant = [&](float lx, float ly) -> ImVec2 {
        return ImVec2(origin.x + lx + (h - ly) * slant_factor, origin.y + ly);
    };

    // Segment A (Top)
    {
        const bool lit = (mask & 0x01) != 0;
        const ImVec2 pts[4] = {
            slant(g + b, g),
            slant(w - g - b, g),
            slant(w - g - t, g + t),
            slant(g + t, g + t)
        };
        DrawSlantedPoly(draw_list, pts, 4,
                        lit ? lit_core : unlit_col,
                        lit_glow, lit);
    }

    // Segment B (Top-Right)
    {
        const bool lit = (mask & 0x02) != 0;
        const ImVec2 pts[4] = {
            slant(w - g - t, g + t + b),
            slant(w - g, g + b),
            slant(w - g, ym - g * 0.5f - b),
            slant(w - g - t, ym - g * 0.5f - t * 0.5f)
        };
        DrawSlantedPoly(draw_list, pts, 4,
                        lit ? lit_core : unlit_col,
                        lit_glow, lit);
    }

    // Segment C (Bottom-Right)
    {
        const bool lit = (mask & 0x04) != 0;
        const ImVec2 pts[4] = {
            slant(w - g - t, ym + g * 0.5f + t * 0.5f),
            slant(w - g, ym + g * 0.5f + b),
            slant(w - g, h - g - b),
            slant(w - g - t, h - g - t - b)
        };
        DrawSlantedPoly(draw_list, pts, 4,
                        lit ? lit_core : unlit_col,
                        lit_glow, lit);
    }

    // Segment D (Bottom)
    {
        const bool lit = (mask & 0x08) != 0;
        const ImVec2 pts[4] = {
            slant(g + t, h - g - t),
            slant(w - g - t, h - g - t),
            slant(w - g - b, h - g),
            slant(g + b, h - g)
        };
        DrawSlantedPoly(draw_list, pts, 4,
                        lit ? lit_core : unlit_col,
                        lit_glow, lit);
    }

    // Segment E (Bottom-Left)
    {
        const bool lit = (mask & 0x10) != 0;
        const ImVec2 pts[4] = {
            slant(g, ym + g * 0.5f + b),
            slant(g + t, ym + g * 0.5f + t * 0.5f),
            slant(g + t, h - g - t - b),
            slant(g, h - g - b)
        };
        DrawSlantedPoly(draw_list, pts, 4,
                        lit ? lit_core : unlit_col,
                        lit_glow, lit);
    }

    // Segment F (Top-Left)
    {
        const bool lit = (mask & 0x20) != 0;
        const ImVec2 pts[4] = {
            slant(g, g + b),
            slant(g + t, g + t + b),
            slant(g + t, ym - g * 0.5f - t * 0.5f),
            slant(g, ym - g * 0.5f - b)
        };
        DrawSlantedPoly(draw_list, pts, 4,
                        lit ? lit_core : unlit_col,
                        lit_glow, lit);
    }

    // Segment G (Middle)
    {
        const bool lit = (mask & 0x40) != 0;
        const ImVec2 pts[6] = {
            slant(g + b, ym),
            slant(g + t, ym - t * 0.5f),
            slant(w - g - t, ym - t * 0.5f),
            slant(w - g - b, ym),
            slant(w - g - t, ym + t * 0.5f),
            slant(g + t, ym + t * 0.5f)
        };
        DrawSlantedPoly(draw_list, pts, 6,
                        lit ? lit_core : unlit_col,
                        lit_glow, lit);
    }
}

void DrawColon(ImDrawList* draw_list, ImVec2 origin, ImVec2 size, bool lit,
               float slant_factor = 0.08f,
               ImU32 lit_core = kAmberLitCore,
               ImU32 lit_glow = kAmberLitGlow,
               ImU32 unlit_col = kAmberUnlit) {
    const float w = size.x;
    const float h = size.y;
    const float r = w * 0.22f;
    const float ym = h * 0.5f;

    auto slant = [&](float lx, float ly) -> ImVec2 {
        return ImVec2(origin.x + lx + (h - ly) * slant_factor, origin.y + ly);
    };

    const ImVec2 c1 = slant(w * 0.5f, ym - h * 0.18f);
    const ImVec2 c2 = slant(w * 0.5f, ym + h * 0.18f);

    if (lit) {
        draw_list->AddCircleFilled(c1, r + 2.0f, lit_glow);
        draw_list->AddCircleFilled(c2, r + 2.0f, lit_glow);
        draw_list->AddCircleFilled(c1, r, lit_core);
        draw_list->AddCircleFilled(c2, r, lit_core);
    } else {
        draw_list->AddCircleFilled(c1, r, unlit_col);
        draw_list->AddCircleFilled(c2, r, unlit_col);
    }
}

// Indicator icon renderers
void DrawRepeatGraphic(ImDrawList* draw_list, ImVec2 center, float size, ImU32 col, ImU32 glow_col, bool lit) {
    const float r = size * 0.42f;
    const float th = 2.0f;

    if (lit) {
        draw_list->AddCircle(center, r, glow_col, 20, th + 2.0f);
    }
    draw_list->AddCircle(center, r, col, 20, th);

    // Arrowhead top-right
    const ImVec2 a1(center.x + r - 3.0f, center.y - 4.0f);
    const ImVec2 a2(center.x + r + 3.0f, center.y);
    const ImVec2 a3(center.x + r - 3.0f, center.y + 4.0f);
    draw_list->AddTriangleFilled(a1, a2, a3, col);

    // Arrowhead bottom-left
    const ImVec2 b1(center.x - r + 3.0f, center.y + 4.0f);
    const ImVec2 b2(center.x - r - 3.0f, center.y);
    const ImVec2 b3(center.x - r + 3.0f, center.y - 4.0f);
    draw_list->AddTriangleFilled(b1, b2, b3, col);
}

void DrawShuffleGraphic(ImDrawList* draw_list, ImVec2 origin, float size, ImU32 col, ImU32 glow_col, bool lit) {
    const float w = size * 1.1f;
    const float h = size * 0.75f;
    const float th = 2.0f;

    // Line 1: top-left to bottom-right
    const ImVec2 p1_0(origin.x, origin.y + 2.0f);
    const ImVec2 p1_1(origin.x + w * 0.35f, origin.y + 2.0f);
    const ImVec2 p1_2(origin.x + w * 0.65f, origin.y + h - 2.0f);
    const ImVec2 p1_3(origin.x + w - 4.0f, origin.y + h - 2.0f);

    // Line 2: bottom-left to top-right
    const ImVec2 p2_0(origin.x, origin.y + h - 2.0f);
    const ImVec2 p2_1(origin.x + w * 0.35f, origin.y + h - 2.0f);
    const ImVec2 p2_2(origin.x + w * 0.65f, origin.y + 2.0f);
    const ImVec2 p2_3(origin.x + w - 4.0f, origin.y + 2.0f);

    if (lit) {
        draw_list->AddLine(p1_0, p1_1, glow_col, th + 2.0f);
        draw_list->AddLine(p1_1, p1_2, glow_col, th + 2.0f);
        draw_list->AddLine(p1_2, p1_3, glow_col, th + 2.0f);

        draw_list->AddLine(p2_0, p2_1, glow_col, th + 2.0f);
        draw_list->AddLine(p2_1, p2_2, glow_col, th + 2.0f);
        draw_list->AddLine(p2_2, p2_3, glow_col, th + 2.0f);
    }

    draw_list->AddLine(p1_0, p1_1, col, th);
    draw_list->AddLine(p1_1, p1_2, col, th);
    draw_list->AddLine(p1_2, p1_3, col, th);

    draw_list->AddLine(p2_0, p2_1, col, th);
    draw_list->AddLine(p2_1, p2_2, col, th);
    draw_list->AddLine(p2_2, p2_3, col, th);

    // Top arrow tip
    draw_list->AddTriangleFilled(ImVec2(origin.x + w - 6.0f, origin.y - 2.0f),
                                 ImVec2(origin.x + w, origin.y + 2.0f),
                                 ImVec2(origin.x + w - 6.0f, origin.y + 6.0f), col);

    // Bottom arrow tip
    draw_list->AddTriangleFilled(ImVec2(origin.x + w - 6.0f, origin.y + h - 6.0f),
                                 ImVec2(origin.x + w, origin.y + h - 2.0f),
                                 ImVec2(origin.x + w - 6.0f, origin.y + h + 2.0f), col);
}

void DrawCloudGraphic(ImDrawList* draw_list, ImVec2 center, float size, ImU32 col, ImU32 glow_col, bool lit) {
    const float y_base = center.y + size * 0.28f;
    const float r_left = size * 0.22f;
    const float r_mid = size * 0.35f;
    const float r_right = size * 0.24f;

    const ImVec2 c_left(center.x - size * 0.28f, y_base - r_left);
    const ImVec2 c_mid(center.x, y_base - r_mid * 1.15f);
    const ImVec2 c_right(center.x + size * 0.28f, y_base - r_right);

    if (lit) {
        draw_list->AddCircleFilled(c_mid, r_mid + 2.0f, glow_col);
        draw_list->AddCircleFilled(c_left, r_left + 2.0f, glow_col);
        draw_list->AddCircleFilled(c_right, r_right + 2.0f, glow_col);
        draw_list->AddRectFilled(ImVec2(c_left.x - 2.0f, y_base - r_left),
                                 ImVec2(c_right.x + 2.0f, y_base + 2.0f), glow_col);
    }

    draw_list->AddCircleFilled(c_mid, r_mid, col);
    draw_list->AddCircleFilled(c_left, r_left, col);
    draw_list->AddCircleFilled(c_right, r_right, col);
    draw_list->AddRectFilled(ImVec2(c_left.x, y_base - r_left),
                             ImVec2(c_right.x, y_base), col);
}

void DrawCddbGraphic(ImDrawList* draw_list, ImVec2 center, float size, ImU32 col, ImU32 glow_col, bool lit) {
    const float r_outer = size * 0.44f;
    const float r_inner = size * 0.16f;
    const float r_hub   = size * 0.25f;

    if (lit) {
        draw_list->AddCircle(center, r_outer, glow_col, 24, 3.5f);
    }
    draw_list->AddCircle(center, r_outer, col, 24, 1.8f);
    draw_list->AddCircle(center, r_hub, col, 20, 1.2f);
    draw_list->AddCircleFilled(center, r_inner, col);

    // Subtle radial light reflection line
    const ImVec2 line_p1(center.x - r_outer * 0.7f, center.y - r_outer * 0.7f);
    const ImVec2 line_p2(center.x - r_hub * 0.7f, center.y - r_hub * 0.7f);
    draw_list->AddLine(line_p1, line_p2, col, 1.2f);
}

} // namespace

void RenderCdDisplay(CdDisplayModel& model, const ImVec2& user_size) {
    ImDrawList* draw_list = ImGui::GetWindowDrawList();

    const float widget_width = (user_size.x > 0.0f) ? user_size.x : 660.0f;
    const float widget_height = (user_size.y > 0.0f) ? user_size.y : 250.0f;

    const ImVec2 screen_pos = ImGui::GetCursorScreenPos();
    const ImVec2 display_end(screen_pos.x + widget_width, screen_pos.y + widget_height);

    // Reserve layout space in ImGui
    ImGui::Dummy(ImVec2(widget_width, widget_height));

    // Outer Chassis Frame (Brushed metal / chassis appearance)
    GetBrushedMetal().RenderPanelChassis(draw_list, screen_pos, display_end, 10.0f);

    const auto& pal = GetThemePalette();
    const ImU32 ind_lit_core = pal.indicator_lit_core;
    const ImU32 ind_lit_glow = pal.indicator_lit_glow;
    const ImU32 ind_unlit = pal.indicator_unlit;
    const ImU32 ind_text = pal.indicator_text;
    const ImU32 ind_muted = pal.indicator_muted;

    // Screw accents in corners
    auto draw_screw = [&](ImVec2 pos) {
        DrawChassisScrew(draw_list, pos);
    };
    draw_screw(ImVec2(screen_pos.x + 12.0f, screen_pos.y + 12.0f));
    draw_screw(ImVec2(display_end.x - 12.0f, screen_pos.y + 12.0f));
    draw_screw(ImVec2(screen_pos.x + 12.0f, display_end.y - 12.0f));
    draw_screw(ImVec2(display_end.x - 12.0f, display_end.y - 12.0f));

    // Inner Smoked Glass Display Area
    const ImVec2 glass_min(screen_pos.x + 24.0f, screen_pos.y + 22.0f);
    const ImVec2 glass_max(display_end.x - 24.0f, display_end.y - 22.0f);
    const float glass_w = glass_max.x - glass_min.x;
    const float glass_h = glass_max.y - glass_min.y;

    // Recessed bezel shadow and border
    draw_list->AddRectFilled(glass_min, glass_max, pal.glass_bg, 6.0f);
    draw_list->AddRect(glass_min, glass_max, pal.bezel_dark, 6.0f, 0, 2.5f);
    draw_list->AddLine(ImVec2(glass_min.x + 1.0f, glass_max.y),
                       ImVec2(glass_max.x - 1.0f, glass_max.y),
                       IsLightTheme() ? IM_COL32(236, 240, 248, 210) : IM_COL32(60, 60, 65, 180), 1.0f);

    // Subtle glass reflection sheen across top half
    draw_list->AddRectFilledMultiColor(
        glass_min,
        ImVec2(glass_max.x, glass_min.y + glass_h * 0.45f),
        IM_COL32(255, 255, 255, 16),
        IM_COL32(255, 255, 255, 10),
        IM_COL32(255, 255, 255, 0),
        IM_COL32(255, 255, 255, 0)
    );

    // Upper Silkscreen / VFD Status Row
    const float header_y = glass_min.y + 12.0f;

    // Left brand header
    draw_list->AddText(ImVec2(glass_min.x + 20.0f, header_y),
                       ind_muted, "COMPACT DISC DIGITAL AUDIO");

    // Status indicators
    const bool has_disc = model.has_disc();
    const bool is_rec = model.is_recording();
    const bool is_play = has_disc && model.is_playing();
    const bool is_pause = has_disc && !is_play && !is_rec;
    const ImU32 play_col = is_play ? ind_lit_core : ind_unlit;
    const ImU32 pause_col = is_pause ? ind_lit_core : ind_unlit;

    if (is_play) {
        draw_list->AddText(ImVec2(glass_min.x + 280.0f, header_y), ind_lit_glow, "> PLAY");
    }
    draw_list->AddText(ImVec2(glass_min.x + 280.0f, header_y), play_col, "> PLAY");

    if (is_pause) {
        draw_list->AddText(ImVec2(glass_min.x + 345.0f, header_y), ind_lit_glow, "|| PAUSE");
    }
    draw_list->AddText(ImVec2(glass_min.x + 345.0f, header_y), pause_col, "|| PAUSE");

    if (is_rec) {
        draw_list->AddText(ImVec2(glass_min.x + 420.0f, header_y), kRedLitGlow, "[o] REC");
        draw_list->AddText(ImVec2(glass_min.x + 420.0f, header_y), kRedLitCore, "[o] REC");
    }

    // Track and Time Headers above 7-segment displays
    const float seg_y = glass_min.y + 36.0f;
    const float seg_digit_h = 76.0f;
    const float seg_digit_w = 40.0f;
    const float seg_digit_gap = 10.0f;

    // "TRACK" label
    draw_list->AddText(ImVec2(glass_min.x + 40.0f, seg_y - 2.0f),
                       ind_text, "TRACK");

    // "TOTAL" label
    char total_tracks_buf[16];
    if (has_disc) {
        std::snprintf(total_tracks_buf, sizeof(total_tracks_buf), "/ %02d", model.total_tracks());
    } else {
        std::snprintf(total_tracks_buf, sizeof(total_tracks_buf), "/ --");
    }
    draw_list->AddText(ImVec2(glass_min.x + 145.0f, seg_y + 40.0f),
                       ind_muted, total_tracks_buf);

    // "MIN" and "SEC" labels (turn red during recording emulation, normal indicator otherwise)
    const ImU32 label_time_col = is_rec ? IM_COL32(230, 70, 60, 220) : ind_text;
    draw_list->AddText(ImVec2(glass_min.x + 295.0f, seg_y - 2.0f),
                       label_time_col, "MIN");
    draw_list->AddText(ImVec2(glass_min.x + 440.0f, seg_y - 2.0f),
                       label_time_col, "SEC");

    // 7-Segment Values
    char track_buf[8];
    char min_buf[8];
    char sec_buf[8];
    if (has_disc) {
        std::snprintf(track_buf, sizeof(track_buf), "%02d", model.current_track_number());
        std::snprintf(min_buf, sizeof(min_buf), "%02d", model.elapsed_minutes());
        std::snprintf(sec_buf, sizeof(sec_buf), "%02d", model.elapsed_seconds());
    } else {
        std::snprintf(track_buf, sizeof(track_buf), "--");
        std::snprintf(min_buf, sizeof(min_buf), "--");
        std::snprintf(sec_buf, sizeof(sec_buf), "--");
    }

    const float digits_start_y = seg_y + 14.0f;

    // Track Digits (2 digits - normal indicator color)
    float cur_x = glass_min.x + 35.0f;
    DrawSevenSegmentDigit(draw_list, ImVec2(cur_x, digits_start_y),
                          ImVec2(seg_digit_w, seg_digit_h), track_buf[0], 0.08f,
                          ind_lit_core, ind_lit_glow, ind_unlit);
    cur_x += seg_digit_w + seg_digit_gap;
    DrawSevenSegmentDigit(draw_list, ImVec2(cur_x, digits_start_y),
                          ImVec2(seg_digit_w, seg_digit_h), track_buf[1], 0.08f,
                          ind_lit_core, ind_lit_glow, ind_unlit);

    // Time Counter Digits: red when recording, normal indicator when not
    const ImU32 timer_lit_core = is_rec ? kRedLitCore : ind_lit_core;
    const ImU32 timer_lit_glow = is_rec ? kRedLitGlow : ind_lit_glow;
    const ImU32 timer_unlit_col = is_rec ? kRedUnlit : ind_unlit;

    // Time Digits (Minutes : Seconds)
    cur_x = glass_min.x + 265.0f;
    DrawSevenSegmentDigit(draw_list, ImVec2(cur_x, digits_start_y),
                          ImVec2(seg_digit_w, seg_digit_h), min_buf[0], 0.08f,
                          timer_lit_core, timer_lit_glow, timer_unlit_col);
    cur_x += seg_digit_w + seg_digit_gap;
    DrawSevenSegmentDigit(draw_list, ImVec2(cur_x, digits_start_y),
                          ImVec2(seg_digit_w, seg_digit_h), min_buf[1], 0.08f,
                          timer_lit_core, timer_lit_glow, timer_unlit_col);
    cur_x += seg_digit_w + 6.0f;

    // Colon between Min and Sec: solid when playing or recording, blinks when paused, unlit when no disc
    bool colon_lit = has_disc;
    if (has_disc && !is_rec && !model.is_playing()) {
        const double phase = std::fmod(model.uptime_seconds(), 1.0);
        colon_lit = (phase < 0.5);
    }
    const float colon_w = 16.0f;
    DrawColon(draw_list, ImVec2(cur_x, digits_start_y),
              ImVec2(colon_w, seg_digit_h), colon_lit, 0.08f,
              timer_lit_core, timer_lit_glow, timer_unlit_col);
    cur_x += colon_w + 6.0f;

    DrawSevenSegmentDigit(draw_list, ImVec2(cur_x, digits_start_y),
                          ImVec2(seg_digit_w, seg_digit_h), sec_buf[0], 0.08f,
                          timer_lit_core, timer_lit_glow, timer_unlit_col);
    cur_x += seg_digit_w + seg_digit_gap;
    DrawSevenSegmentDigit(draw_list, ImVec2(cur_x, digits_start_y),
                          ImVec2(seg_digit_w, seg_digit_h), sec_buf[1], 0.08f,
                          timer_lit_core, timer_lit_glow, timer_unlit_col);

    // Indicators Row Underneath
    // Indicators: "repeat (track/disk)", "shuffle", "cloud", "CDDB"
    const float indicator_y = digits_start_y + seg_digit_h + 12.0f;
    const float ind_tile_h = 34.0f;
    const float ind_tile_w = (glass_w - 50.0f) / 4.0f;

    const bool cloud_active = model.is_cloud_active();
    const bool is_connected = (model.connectivity_status() == ConnectivityStatus::Connected);

    // Indicator 1: REPEAT (track / disk)
    {
        const ImVec2 tile_pos(glass_min.x + 10.0f + 0 * (ind_tile_w + 10.0f), indicator_y);
        const bool repeat_on = (model.repeat_mode() != RepeatMode::Off);
        const ImU32 col_core = repeat_on ? kGreenLitCore : kGreenUnlit;
        const ImU32 col_glow = repeat_on ? kGreenLitGlow : 0;
        const float text_y = tile_pos.y + (ind_tile_h - ImGui::GetTextLineHeight()) * 0.5f;

        // Background slot
        draw_list->AddRectFilled(tile_pos, ImVec2(tile_pos.x + ind_tile_w, tile_pos.y + ind_tile_h),
                                 IM_COL32(8, 16, 10, 200), 4.0f);
        draw_list->AddRect(tile_pos, ImVec2(tile_pos.x + ind_tile_w, tile_pos.y + ind_tile_h),
                           repeat_on ? IM_COL32(30, 90, 45, 180) : IM_COL32(18, 30, 20, 180), 4.0f);

        // Graphic icon
        DrawRepeatGraphic(draw_list, ImVec2(tile_pos.x + 20.0f, tile_pos.y + ind_tile_h * 0.5f),
                          20.0f, col_core, col_glow, repeat_on);

        // Label
        std::string label = "REPEAT";
        if (model.repeat_mode() == RepeatMode::Disc) {
            label += " DISC";
        } else if (model.repeat_mode() == RepeatMode::Track) {
            label += " 1";
        }
        if (repeat_on) {
            draw_list->AddText(ImVec2(tile_pos.x + 36.0f, text_y), col_glow, label.c_str());
        }
        draw_list->AddText(ImVec2(tile_pos.x + 36.0f, text_y), col_core, label.c_str());

        // Mouse click support
        ImGui::SetCursorScreenPos(tile_pos);
        if (ImGui::InvisibleButton("RepeatIndicatorBtn", ImVec2(ind_tile_w, ind_tile_h))) {
            model.toggle_repeat();
        }
        if (ImGui::IsItemHovered()) {
            draw_list->AddRect(tile_pos, ImVec2(tile_pos.x + ind_tile_w, tile_pos.y + ind_tile_h),
                               IM_COL32(120, 255, 150, 120), 4.0f);
        }
    }

    // Indicator 2: SHUFFLE
    {
        const ImVec2 tile_pos(glass_min.x + 10.0f + 1 * (ind_tile_w + 10.0f), indicator_y);
        const bool shuffle_on = model.is_shuffle();
        const ImU32 col_core = shuffle_on ? kGreenLitCore : kGreenUnlit;
        const ImU32 col_glow = shuffle_on ? kGreenLitGlow : 0;
        const float text_y = tile_pos.y + (ind_tile_h - ImGui::GetTextLineHeight()) * 0.5f;

        draw_list->AddRectFilled(tile_pos, ImVec2(tile_pos.x + ind_tile_w, tile_pos.y + ind_tile_h),
                                 IM_COL32(8, 16, 10, 200), 4.0f);
        draw_list->AddRect(tile_pos, ImVec2(tile_pos.x + ind_tile_w, tile_pos.y + ind_tile_h),
                           shuffle_on ? IM_COL32(30, 90, 45, 180) : IM_COL32(18, 30, 20, 180), 4.0f);

        DrawShuffleGraphic(draw_list, ImVec2(tile_pos.x + 12.0f, tile_pos.y + 9.0f),
                           18.0f, col_core, col_glow, shuffle_on);

        if (shuffle_on) {
            draw_list->AddText(ImVec2(tile_pos.x + 40.0f, text_y), col_glow, "SHUFFLE");
        }
        draw_list->AddText(ImVec2(tile_pos.x + 40.0f, text_y), col_core, "SHUFFLE");

        ImGui::SetCursorScreenPos(tile_pos);
        if (ImGui::InvisibleButton("ShuffleIndicatorBtn", ImVec2(ind_tile_w, ind_tile_h))) {
            model.toggle_shuffle();
        }
        if (ImGui::IsItemHovered()) {
            draw_list->AddRect(tile_pos, ImVec2(tile_pos.x + ind_tile_w, tile_pos.y + ind_tile_h),
                               IM_COL32(120, 255, 150, 120), 4.0f);
        }
    }

    // Indicator 3: CLOUD
    {
        const ImVec2 tile_pos(glass_min.x + 10.0f + 2 * (ind_tile_w + 10.0f), indicator_y);
        ImU32 col_core = kGreenUnlit;
        ImU32 col_glow = 0;
        bool is_lit = false;
        const float text_y = tile_pos.y + (ind_tile_h - ImGui::GetTextLineHeight()) * 0.5f;

        if (cloud_active) {
            is_lit = true;
            if (is_connected) {
                col_core = kGreenLitCore;
                col_glow = kGreenLitGlow;
            } else {
                col_core = kRedLitCore;
                col_glow = kRedLitGlow;
            }
        }

        draw_list->AddRectFilled(tile_pos, ImVec2(tile_pos.x + ind_tile_w, tile_pos.y + ind_tile_h),
                                 IM_COL32(8, 16, 10, 200), 4.0f);
        draw_list->AddRect(tile_pos, ImVec2(tile_pos.x + ind_tile_w, tile_pos.y + ind_tile_h),
                           is_lit ? (is_connected ? IM_COL32(30, 90, 45, 180) : IM_COL32(110, 30, 25, 180))
                                  : IM_COL32(18, 30, 20, 180), 4.0f);

        DrawCloudGraphic(draw_list, ImVec2(tile_pos.x + 22.0f, tile_pos.y + ind_tile_h * 0.5f),
                         20.0f, col_core, col_glow, is_lit);

        if (is_lit) {
            draw_list->AddText(ImVec2(tile_pos.x + 44.0f, text_y), col_glow, "CLOUD");
        }
        draw_list->AddText(ImVec2(tile_pos.x + 44.0f, text_y), col_core, "CLOUD");

        ImGui::SetCursorScreenPos(tile_pos);
        ImGui::InvisibleButton("CloudIndicatorBtn", ImVec2(ind_tile_w, ind_tile_h));
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Cloud Library (Disabled — coming in a future milestone)");
        }
    }

    // Indicator 4: CDDB
    {
        const ImVec2 tile_pos(glass_min.x + 10.0f + 3 * (ind_tile_w + 10.0f), indicator_y);
        const CddbStatus cddb_status = model.cddb_status();
        ImU32 col_core = kGreenUnlit;
        ImU32 col_glow = 0;
        ImU32 border_col = IM_COL32(18, 30, 20, 180);
        bool is_lit = false;
        const float text_y = tile_pos.y + (ind_tile_h - ImGui::GetTextLineHeight()) * 0.5f;

        switch (cddb_status) {
            case CddbStatus::Inactive:
                break;
            case CddbStatus::Querying: {
                const bool blink_on = (std::fmod(model.uptime_seconds(), 0.25) < 0.125);
                if (blink_on) {
                    is_lit = true;
                    col_core = kGreenLitCore;
                    col_glow = kGreenLitGlow;
                    border_col = IM_COL32(30, 90, 45, 180);
                }
                break;
            }
            case CddbStatus::Succeeded:
                is_lit = true;
                col_core = kGreenLitCore;
                col_glow = kGreenLitGlow;
                border_col = IM_COL32(30, 90, 45, 180);
                break;
            case CddbStatus::Failed:
                is_lit = true;
                col_core = kRedLitCore;
                col_glow = kRedLitGlow;
                border_col = IM_COL32(110, 30, 25, 180);
                break;
        }

        draw_list->AddRectFilled(tile_pos, ImVec2(tile_pos.x + ind_tile_w, tile_pos.y + ind_tile_h),
                                 IM_COL32(8, 16, 10, 200), 4.0f);
        draw_list->AddRect(tile_pos, ImVec2(tile_pos.x + ind_tile_w, tile_pos.y + ind_tile_h),
                           border_col, 4.0f);

        DrawCddbGraphic(draw_list, ImVec2(tile_pos.x + 22.0f, tile_pos.y + ind_tile_h * 0.5f),
                        20.0f, col_core, col_glow, is_lit);

        if (is_lit) {
            draw_list->AddText(ImVec2(tile_pos.x + 44.0f, text_y), col_glow, "CDDB");
        }
        draw_list->AddText(ImVec2(tile_pos.x + 44.0f, text_y), col_core, "CDDB");

        ImGui::SetCursorScreenPos(tile_pos);
        if (ImGui::InvisibleButton("CddbIndicatorBtn", ImVec2(ind_tile_w, ind_tile_h))) {
            if (cddb_status == CddbStatus::Failed) {
                model.retry_cddb_lookup();
            }
        }
        if (ImGui::IsItemHovered()) {
            if (cddb_status == CddbStatus::Failed) {
                draw_list->AddRect(tile_pos, ImVec2(tile_pos.x + ind_tile_w, tile_pos.y + ind_tile_h),
                                   IM_COL32(255, 120, 120, 140), 4.0f);
                ImGui::SetTooltip("CDDB lookup failed — click to retry");
            } else if (cddb_status == CddbStatus::Querying) {
                ImGui::SetTooltip("Querying CDDB...");
            } else if (cddb_status == CddbStatus::Succeeded) {
                ImGui::SetTooltip("CDDB connected");
            } else {
                ImGui::SetTooltip("CDDB inactive");
            }
        }
    }

    // Clickable Segmented Track Progress Bar at the bottom of the smoked glass display
    {
        constexpr int kProgressSegments = 30;
        constexpr float kSegGap = 3.5f;
        constexpr float kSegHeight = 6.5f;
        constexpr float kHitPadY = 5.0f;

        const float bar_x = glass_min.x + 20.0f;
        const float bar_w = glass_w - 40.0f;
        const float bar_y = indicator_y + ind_tile_h + 11.0f;
        const float seg_w = (bar_w - static_cast<float>(kProgressSegments - 1) * kSegGap) /
                            static_cast<float>(kProgressSegments);

        const ImVec2 hit_pos(bar_x, bar_y - kHitPadY);
        const ImVec2 hit_size(bar_w, kSegHeight + 2.0f * kHitPadY);
        ImGui::SetCursorScreenPos(hit_pos);
        ImGui::InvisibleButton("TrackProgressBar", hit_size);

        const bool bar_hovered = has_disc && !is_rec && ImGui::IsItemHovered();
        const bool bar_clicked = has_disc && !is_rec && ImGui::IsItemClicked(ImGuiMouseButton_Left);

        double hover_frac = 0.0;
        if (bar_hovered || bar_clicked) {
            const float mouse_x = ImGui::GetIO().MousePos.x;
            hover_frac = std::clamp(
                static_cast<double>(mouse_x - bar_x) / static_cast<double>(bar_w),
                0.0,
                1.0);
        }

        if (bar_clicked) {
            model.seek_to_track_fraction(hover_frac);
        }

        const int dur_sec = model.track_duration_seconds();
        const double progress = (has_disc && dur_sec > 0)
            ? std::clamp(model.track_elapsed_seconds() / static_cast<double>(dur_sec), 0.0, 1.0)
            : 0.0;
        const int lit_segments = has_disc
            ? std::clamp(static_cast<int>(std::round(progress * kProgressSegments)), 0, kProgressSegments)
            : 0;
        const int hover_seg = bar_hovered
            ? std::clamp(static_cast<int>(std::floor(hover_frac * kProgressSegments)), 0, kProgressSegments - 1)
            : -1;

        const ImU32 seg_lit_core = is_rec ? kRedLitCore : ind_lit_core;
        const ImU32 seg_glow_outer = is_rec
            ? IM_COL32(230, 40, 30, 45)
            : (IsLightTheme() ? IM_COL32(30, 130, 255, 45) : IM_COL32(255, 110, 0, 45));
        const ImU32 seg_glow_inner = is_rec
            ? IM_COL32(230, 40, 30, 120)
            : (IsLightTheme() ? IM_COL32(45, 155, 255, 120) : IM_COL32(255, 130, 0, 120));
        const ImU32 seg_unlit = is_rec ? kRedUnlit : ind_unlit;

        for (int i = 0; i < kProgressSegments; ++i) {
            const float sx = bar_x + static_cast<float>(i) * (seg_w + kSegGap);
            const ImVec2 s_min(sx, bar_y);
            const ImVec2 s_max(sx + seg_w, bar_y + kSegHeight);
            const bool is_lit = (i < lit_segments);
            const bool is_hover_marker = (i == hover_seg);

            if (is_lit) {
                draw_list->AddRect(
                    ImVec2(s_min.x - 1.5f, s_min.y - 1.5f),
                    ImVec2(s_max.x + 1.5f, s_max.y + 1.5f),
                    seg_glow_outer, 2.0f, 0, 4.0f);
                draw_list->AddRect(s_min, s_max, seg_glow_inner, 1.5f, 0, 4.0f);
                draw_list->AddRectFilled(s_min, s_max, seg_lit_core, 1.0f);
            } else if (is_hover_marker) {
                draw_list->AddRect(s_min, s_max, seg_glow_inner, 1.5f, 0, 3.0f);
                draw_list->AddRectFilled(
                    s_min, s_max,
                    IsLightTheme() ? IM_COL32(55, 155, 235, 220) : IM_COL32(180, 115, 20, 220), 1.0f);
            } else {
                draw_list->AddRectFilled(s_min, s_max, seg_unlit, 1.0f);
            }

            if (is_hover_marker) {
                draw_list->AddRect(
                    ImVec2(s_min.x - 1.0f, s_min.y - 1.0f),
                    ImVec2(s_max.x + 1.0f, s_max.y + 1.0f),
                    IsLightTheme() ? IM_COL32(140, 215, 255, 230) : IM_COL32(255, 220, 120, 230), 1.0f, 0, 1.2f);
            }
        }

        if (bar_hovered && dur_sec > 0) {
            const int target_sec = std::clamp(
                static_cast<int>(std::llround(hover_frac * static_cast<double>(dur_sec))),
                0,
                dur_sec);
            ImGui::SetTooltip("Seek to %02d:%02d / %02d:%02d",
                              target_sec / 60, target_sec % 60,
                              dur_sec / 60, dur_sec % 60);
        }
    }

    // Restore cursor position to right below the display widget
    ImGui::SetCursorScreenPos(ImVec2(screen_pos.x, display_end.y + 14.0f));
    ImGui::Dummy(ImVec2(widget_width, 0.0f));
}

} // namespace mycds::gui
