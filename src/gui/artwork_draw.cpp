#include "artwork_draw.h"

#include <algorithm>

#include "cd_ui_style.h"

namespace mycds::gui {

void DrawStylizedOpticalDisc(ImDrawList* draw_list, const ImVec2& center, float radius,
                             const UiTheme& theme, const WidgetState& state,
                             bool show_sheen) {
    if (!draw_list || radius <= 0.0f) {
        return;
    }

    const auto& content = theme.content;
    const auto& controls = theme.controls;

    if (state.enabled) {
        const ImU32 disc_fill = content.disc_fill.resolve(state);
        const ImU32 disc_rim = content.disc_rim.resolve(state);

        draw_list->AddCircleFilled(center, radius, disc_fill, 48);

        if (show_sheen) {
            const float s1 = radius * 0.63f;
            const float s2 = radius * 0.21f;
            const float sheen_thick = std::max(2.0f, radius * 0.13f);
            draw_list->AddLine(ImVec2(center.x - s1, center.y - s1 * 0.92f),
                               ImVec2(center.x - s2, center.y - s2 * 0.88f),
                               content.disc_sheen, sheen_thick);
            draw_list->AddLine(ImVec2(center.x + s2, center.y + s2 * 0.88f),
                               ImVec2(center.x + s1, center.y + s1 * 0.92f),
                               content.disc_sheen, sheen_thick);
        }

        draw_list->AddCircle(center, radius, disc_rim, 48, state.active ? 2.0f : 1.6f);
        draw_list->AddCircle(center, radius * 0.68f, content.disc_ring_mid, 36, 1.0f);
        draw_list->AddCircle(center, radius * 0.34f, content.disc_ring_inner, 28, 1.2f);
    } else {
        draw_list->AddCircleFilled(center, radius, content.disc_empty_fill, 48);
        draw_list->AddCircle(center, radius, content.disc_empty_rim, 48, 1.4f);
        draw_list->AddCircle(center, radius * 0.68f, content.disc_empty_rim, 36, 1.0f);
        draw_list->AddCircle(center, radius * 0.34f, content.disc_empty_rim, 28, 1.1f);
    }

    // Center spindle hole
    draw_list->AddCircleFilled(center, radius * 0.14f, controls.socket_bg, 20);
    draw_list->AddCircle(center, radius * 0.14f,
                         state.enabled ? content.disc_ring_inner : content.disc_empty_rim,
                         20, 1.1f);
}

void DrawJewelCasePlaceholder(ImDrawList* draw_list, const ImVec2& case_min, const ImVec2& case_max,
                              const UiTheme& theme, const WidgetState& state) {
    if (!draw_list) {
        return;
    }

    const auto& content = theme.content;
    const float case_size = case_max.x - case_min.x;
    const ImU32 case_bg = content.card_bg.resolve(state);
    draw_list->AddRectFilled(case_min, case_max, case_bg, 4.0f);

    // Jewel case spine on the left
    const float spine_w = std::max(10.0f, case_size * 0.075f);
    draw_list->AddRectFilled(case_min, ImVec2(case_min.x + spine_w, case_max.y),
                             content.jewel_spine_bg, 3.0f);
    draw_list->AddLine(ImVec2(case_min.x + spine_w, case_min.y + 1.0f),
                       ImVec2(case_min.x + spine_w, case_max.y - 1.0f),
                       content.jewel_spine_line, 1.0f);

    // Optical disc centered in the remaining case area
    const ImVec2 disc_center(
        case_min.x + spine_w + (case_size - spine_w) * 0.5f,
        case_min.y + (case_max.y - case_min.y) * 0.5f
    );
    const float disc_r = std::max(12.0f, (case_size - spine_w) * 0.38f);
    DrawStylizedOpticalDisc(draw_list, disc_center, disc_r, theme, state, false);

    // Selection / hover outline
    if (state.active) {
        DrawDiffusedRectOutline(draw_list, case_min, case_max, 4.0f,
                                theme.controls.icon_accent.hovered, 1.5f, true, theme);
    } else {
        draw_list->AddRect(case_min, case_max, content.card_border.resolve(state), 4.0f, 0, 1.2f);
    }
}

void DrawCdRomDriveIcon(ImDrawList* draw_list, const ImVec2& center,
                        bool has_disc, const UiTheme& theme, const WidgetState& state) {
    if (!draw_list) {
        return;
    }

    const auto& content = theme.content;
    const auto& display = theme.display;
    const auto& controls = theme.controls;

    WidgetState disc_state = state;
    disc_state.enabled = has_disc;

    const ImVec2 disc_center(center.x, center.y - 10.0f);
    DrawStylizedOpticalDisc(draw_list, disc_center, 38.0f, theme, disc_state, true);

    // Optical drive front bezel / tray unit overlapping the bottom of the disc
    const ImVec2 drive_min(center.x - 46.0f, center.y + 20.0f);
    const ImVec2 drive_max(center.x + 46.0f, center.y + 44.0f);
    DrawHardwareButtonSocket(draw_list,
                             ImVec2(drive_min.x - 2.0f, drive_min.y - 2.0f),
                             ImVec2(drive_max.x + 2.0f, drive_max.y + 2.0f),
                             theme);
    DrawButtonBrushedFace(draw_list, drive_min, drive_max,
                          WidgetState{.enabled = true, .hovered = state.hovered, .pressed = false, .active = false},
                          theme);

    // Recessed disc tray slot
    draw_list->AddRectFilled(ImVec2(drive_min.x + 8.0f, drive_min.y + 6.0f),
                             ImVec2(drive_max.x - 8.0f, drive_min.y + 10.0f),
                             content.drive_slot_bg, 1.5f);

    // Drive status LED on bottom-left of bezel
    const ImVec2 led_pos(drive_min.x + 13.0f, drive_max.y - 7.0f);
    if (has_disc) {
        draw_list->AddCircleFilled(led_pos, 4.5f, display.status_ok.lit_glow, 12);
        draw_list->AddCircleFilled(led_pos, 2.3f, display.status_ok.lit_core, 12);
    } else {
        draw_list->AddCircleFilled(led_pos, 2.2f, controls.mini_led_off, 12);
    }

    // Small eject button detail on bottom-right of bezel
    const ImVec2 ej_min(drive_max.x - 19.0f, drive_max.y - 9.0f);
    const ImVec2 ej_max(drive_max.x - 9.0f, drive_max.y - 5.0f);
    draw_list->AddRectFilled(ej_min, ej_max, content.drive_eject_fill, 1.0f);
    draw_list->AddRect(ej_min, ej_max, content.drive_eject_border, 1.0f);
}

void DrawBrowserEntryIcon(ImDrawList* draw_list, const ImVec2& center,
                          bool is_parent, bool is_dir, bool is_image,
                          const UiTheme& theme, const WidgetState& state) {
    if (!draw_list) {
        return;
    }

    const auto& content = theme.content;

    if (is_parent || is_dir) {
        const ImU32 fill_col = is_parent ? content.parent_folder_fill : content.folder_fill;
        const ImU32 rim_col = is_parent
            ? content.parent_folder_rim.resolve(state)
            : content.folder_rim.resolve(state);

        // Folder tab + body
        const ImVec2 tab_min(center.x - 24.0f, center.y - 18.0f);
        const ImVec2 tab_max(center.x - 4.0f, center.y - 11.0f);
        draw_list->AddRectFilled(tab_min, tab_max, fill_col, 3.0f, ImDrawFlags_RoundCornersTop);
        draw_list->AddRect(tab_min, tab_max, rim_col, 3.0f, ImDrawFlags_RoundCornersTop, 1.4f);

        const ImVec2 body_min(center.x - 24.0f, center.y - 12.0f);
        const ImVec2 body_max(center.x + 24.0f, center.y + 18.0f);
        draw_list->AddRectFilled(body_min, body_max, fill_col, 4.0f);
        draw_list->AddRect(body_min, body_max, rim_col, 4.0f, 0, state.active ? 2.0f : 1.5f);

        if (is_parent) {
            DrawDiffusedLine(draw_list, ImVec2(center.x, center.y + 10.0f),
                             ImVec2(center.x, center.y - 3.0f), rim_col, 2.0f, state.active, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 6.0f, center.y + 2.0f),
                             ImVec2(center.x, center.y - 4.0f), rim_col, 2.0f, state.active, theme);
            DrawDiffusedLine(draw_list, ImVec2(center.x + 6.0f, center.y + 2.0f),
                             ImVec2(center.x, center.y - 4.0f), rim_col, 2.0f, state.active, theme);
        }
        return;
    }

    if (is_image) {
        DrawStylizedOpticalDisc(draw_list, center, 22.0f, theme, state, true);
        return;
    }

    // Generic file document icon with folded corner
    const ImVec2 doc_min(center.x - 16.0f, center.y - 21.0f);
    const ImVec2 doc_max(center.x + 16.0f, center.y + 21.0f);
    const ImU32 rim = content.file_doc_rim.resolve(state);
    draw_list->AddRectFilled(doc_min, doc_max, content.file_doc_fill, 3.0f);
    draw_list->AddRect(doc_min, doc_max, rim, 3.0f, 0, state.active ? 1.8f : 1.3f);
    draw_list->AddLine(ImVec2(doc_min.x + 6.0f, center.y - 6.0f),
                       ImVec2(doc_max.x - 6.0f, center.y - 6.0f), content.file_doc_lines, 1.4f);
    draw_list->AddLine(ImVec2(doc_min.x + 6.0f, center.y + 1.0f),
                       ImVec2(doc_max.x - 6.0f, center.y + 1.0f), content.file_doc_lines, 1.4f);
    draw_list->AddLine(ImVec2(doc_min.x + 6.0f, center.y + 8.0f),
                       ImVec2(doc_max.x - 10.0f, center.y + 8.0f), content.file_doc_lines, 1.4f);
}

} // namespace mycds::gui
