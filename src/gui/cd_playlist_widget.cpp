#include "cd_playlist_widget.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "cd_brushed_metal.h"
#include "cd_layout.h"
#include "cd_ui_style.h"

namespace mycds::gui {

namespace {

constexpr ImU32 kAmberLitCore = IM_COL32(255, 175, 20, 255);
constexpr ImU32 kAmberLitGlow = IM_COL32(255, 130, 0, 75);
constexpr ImU32 kAmberMuted   = IM_COL32(180, 120, 45, 200);

constexpr ImU32 kGreenLitCore = IM_COL32(65, 255, 115, 255);
constexpr ImU32 kGreenLitGlow = IM_COL32(35, 210, 75, 75);

constexpr ImU32 kGlassBg      = IM_COL32(10, 8, 7, 255);
constexpr ImU32 kBezelDark    = IM_COL32(18, 18, 20, 255);
constexpr ImU32 kBezelLight   = IM_COL32(50, 50, 54, 255);
constexpr ImU32 kChassisFrame = IM_COL32(28, 28, 32, 255);

} // namespace

void RenderCdPlaylist(CdDisplayModel& model, const ImVec2& user_size) {
    ImDrawList* draw_list = ImGui::GetWindowDrawList();

    const float widget_width = (user_size.x > 0.0f) ? std::max(LayoutConstants::kMinPlaylistWidth, user_size.x) : 680.0f;
    const float widget_height = (user_size.y > 0.0f) ? std::max(LayoutConstants::kMinPlaylistHeight, user_size.y) : 480.0f;

    const ImVec2 screen_pos = ImGui::GetCursorScreenPos();
    const ImVec2 display_end(screen_pos.x + widget_width, screen_pos.y + widget_height);

    // Reserve layout space in ImGui
    ImGui::Dummy(ImVec2(widget_width, widget_height));

    // Outer Chassis Frame
    GetBrushedMetal().RenderPanelChassis(draw_list, screen_pos, display_end, 10.0f);

    const auto& pal = GetThemePalette();
    const ImU32 ind_lit_core = pal.indicator_lit_core;
    const ImU32 ind_muted = pal.indicator_muted;

    // Corner screw accents
    auto draw_screw = [&](ImVec2 pos) {
        DrawChassisScrew(draw_list, pos);
    };
    draw_screw(ImVec2(screen_pos.x + 12.0f, screen_pos.y + 12.0f));
    draw_screw(ImVec2(display_end.x - 12.0f, screen_pos.y + 12.0f));
    draw_screw(ImVec2(screen_pos.x + 12.0f, display_end.y - 12.0f));
    draw_screw(ImVec2(display_end.x - 12.0f, display_end.y - 12.0f));

    // Inner Smoked Glass Window
    const ImVec2 glass_min(screen_pos.x + 24.0f, screen_pos.y + 20.0f);
    const ImVec2 glass_max(display_end.x - 24.0f, display_end.y - 20.0f);
    const float glass_w = glass_max.x - glass_min.x;
    const float glass_h = glass_max.y - glass_min.y;

    draw_list->AddRectFilled(glass_min, glass_max, pal.glass_bg, 6.0f);
    draw_list->AddRect(glass_min, glass_max, pal.bezel_dark, 6.0f, 0, 2.5f);
    draw_list->AddLine(ImVec2(glass_min.x + 1.0f, glass_max.y),
                       ImVec2(glass_max.x - 1.0f, glass_max.y),
                       IsLightTheme() ? IM_COL32(236, 240, 248, 210) : IM_COL32(60, 60, 65, 180), 1.0f);

    // Glass glare reflection
    draw_list->AddRectFilledMultiColor(
        glass_min,
        ImVec2(glass_max.x, glass_min.y + glass_h * 0.35f),
        IM_COL32(255, 255, 255, 14),
        IM_COL32(255, 255, 255, 8),
        IM_COL32(255, 255, 255, 0),
        IM_COL32(255, 255, 255, 0)
    );

    // Header Row
    const float text_line_h = ImGui::GetTextLineHeight();
    const float header_y = glass_min.y + 10.0f;

    // Total tracks and duration summary
    int total_duration = 0;
    for (const auto& trk : model.tracks()) {
        total_duration += trk.duration_seconds;
    }
    const int total_min = total_duration / 60;
    const int total_sec = total_duration % 60;
    char disc_info_buf[32];
    std::snprintf(disc_info_buf, sizeof(disc_info_buf), "%d TRACKS  [%02d:%02d]",
                  model.total_tracks(), total_min, total_sec);
    const float info_w = ImGui::CalcTextSize(disc_info_buf).x;
    const float summary_x = glass_max.x - info_w - 16.0f;
    draw_list->AddText(ImVec2(summary_x, header_y),
                       ind_muted, disc_info_buf);

    if (model.has_cddb_data()) {
        const std::string& artist = model.artist_name();
        const std::string& album = model.album_title();

        const float artist_x = glass_min.x + 16.0f;
        const float artist_max_x = summary_x - 12.0f;
        if (artist_max_x > artist_x) {
            draw_list->PushClipRect(ImVec2(artist_x, header_y),
                                    ImVec2(artist_max_x, header_y + text_line_h), true);
            draw_list->AddText(ImVec2(artist_x, header_y), ind_lit_core, artist.c_str());
            draw_list->PopClipRect();
        }

        const float artist_w = ImGui::CalcTextSize(artist.c_str()).x;
        // Position album name in the space previously occupied by "TRACK PLAYLIST"
        const float album_x = std::max(glass_min.x + 250.0f, artist_x + artist_w + 20.0f);
        const float max_album_w = summary_x - album_x - 12.0f;
        if (max_album_w > 24.0f) {
            draw_list->PushClipRect(ImVec2(album_x, header_y),
                                    ImVec2(summary_x - 12.0f, header_y + text_line_h), true);
            draw_list->AddText(ImVec2(album_x, header_y), ind_lit_core, album.c_str());
            draw_list->PopClipRect();
        }
    } else {
        const float cd_label_x = glass_min.x + 16.0f;
        const float cd_label_max_x = summary_x - 12.0f;
        if (cd_label_max_x > cd_label_x) {
            draw_list->PushClipRect(ImVec2(cd_label_x, header_y),
                                    ImVec2(cd_label_max_x, header_y + text_line_h), true);
            draw_list->AddText(ImVec2(cd_label_x, header_y),
                               ind_muted, "COMPACT DISC DIGITAL AUDIO");
            draw_list->PopClipRect();
        }

        const float playlist_title_x = glass_min.x + 250.0f;
        const float playlist_title_w = ImGui::CalcTextSize("TRACK PLAYLIST").x;
        if (summary_x - playlist_title_x >= playlist_title_w + 12.0f) {
            draw_list->AddText(ImVec2(playlist_title_x, header_y),
                               ind_lit_core, "TRACK PLAYLIST");
        }
    }

    // Column Headers
    const float col_header_y = header_y + text_line_h + 8.0f;
    draw_list->AddLine(ImVec2(glass_min.x + 12.0f, col_header_y - 2.0f),
                       ImVec2(glass_max.x - 12.0f, col_header_y - 2.0f),
                       IsLightTheme() ? IM_COL32(28, 48, 76, 200) : IM_COL32(50, 40, 30, 200), 1.0f);

    const float col_track_x = glass_min.x + 20.0f;
    const float col_title_x = glass_min.x + 85.0f;
    const float col_time_x  = glass_max.x - 85.0f;

    draw_list->AddText(ImVec2(col_track_x, col_header_y), ind_muted, "TRK");
    draw_list->AddText(ImVec2(col_title_x, col_header_y), ind_muted, "TITLE");
    draw_list->AddText(ImVec2(col_time_x, col_header_y),  ind_muted, "TIME");

    draw_list->AddLine(ImVec2(glass_min.x + 12.0f, col_header_y + text_line_h + 3.0f),
                       ImVec2(glass_max.x - 12.0f, col_header_y + text_line_h + 3.0f),
                       IsLightTheme() ? IM_COL32(34, 58, 92, 255) : IM_COL32(60, 48, 34, 255), 1.0f);

    // Child Window for Scrollable Sparse Track List
    const float list_start_y = col_header_y + text_line_h + 8.0f;
    const float list_h = glass_max.y - list_start_y - 8.0f;
    const float list_w = glass_w - 24.0f;

    ImGui::SetCursorScreenPos(ImVec2(glass_min.x + 12.0f, list_start_y));

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.04f, 0.04f, 0.05f, 0.6f));
    if (IsLightTheme()) {
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.18f, 0.45f, 0.78f, 0.65f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.25f, 0.58f, 0.95f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(0.35f, 0.68f, 1.0f, 1.0f));
    } else {
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.6f, 0.35f, 0.08f, 0.6f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.9f, 0.55f, 0.12f, 0.8f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(1.0f, 0.65f, 0.15f, 1.0f));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 3.0f));

    // Increase font size specifically for the tracklist items
    ImGui::PushFont(nullptr, 16.5f);

    ImGui::BeginChild("TrackListChild", ImVec2(list_w, list_h), false,
                      ImGuiWindowFlags_NoMove);

    if (!model.playback_error().empty()) {
        ImGui::TextColored(ImVec4(1.0f, 0.38f, 0.35f, 1.0f), "Playback Error: %s",
                           model.playback_error().c_str());
        ImGui::Spacing();
    }

    if (model.tracks().empty()) {
        ImGui::Spacing();
        if (model.is_loading_disc()) {
            ImGui::TextColored(ImVec4(0.30f, 0.75f, 1.0f, 0.95f),
                               "LOADING DISC...");
            if (!model.loading_source_path().empty()) {
                ImGui::TextColored(ImVec4(0.62f, 0.70f, 0.80f, 0.85f),
                                   "Reading %s", model.loading_source_path().c_str());
            }
        } else {
            ImGui::TextColored(
                IsLightTheme() ? ImVec4(0.30f, 0.72f, 1.0f, 0.95f) : ImVec4(1.0f, 0.69f, 0.08f, 0.85f),
                "NO DISC LOADED");
            ImGui::TextColored(ImVec4(0.62f, 0.70f, 0.80f, 0.85f),
                               "Press [E] or click Eject to open a physical CD or .cue/.toc image.");
        }
    }

    ImDrawList* child_draw_list = ImGui::GetWindowDrawList();
    const int current_track_num = model.current_track_number();
    const float track_text_h = ImGui::GetTextLineHeight();
    const float item_h = std::max(27.0f, track_text_h + 8.0f);
    const float avail_w = ImGui::GetContentRegionAvail().x;
    static int dblclick_suppress_track = -1;

    for (size_t track_idx = 0; track_idx < model.tracks().size(); ++track_idx) {
        const auto& track = model.tracks()[track_idx];
        const bool is_active = (track.number == current_track_num);
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        const ImVec2 row_size(avail_w, item_h);
        const ImVec2 row_end(row_pos.x + row_size.x, row_pos.y + row_size.y);

        // Invisible button for row interaction / clicking
        char btn_id[32];
        std::snprintf(btn_id, sizeof(btn_id), "TrackRow_%d", track.number);
        const bool clicked = ImGui::InvisibleButton(btn_id, row_size);
        const bool hovered = ImGui::IsItemHovered();
        const bool double_clicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        if (double_clicked) {
            dblclick_suppress_track = track.number;
            model.play_track(track.number);
        } else if (clicked) {
            if (dblclick_suppress_track == track.number) {
                dblclick_suppress_track = -1;
            } else {
                model.jump_to_track(track.number);
            }
        }

        // Row background rendering
        if (is_active) {
            child_draw_list->AddRectFilled(row_pos, row_end, IM_COL32(30, 160, 65, 45), 4.0f);
            child_draw_list->AddRect(row_pos, row_end, IM_COL32(50, 220, 95, 120), 4.0f, 0, 1.2f);
        } else if (hovered) {
            child_draw_list->AddRectFilled(
                row_pos, row_end,
                IsLightTheme() ? IM_COL32(65, 165, 255, 36) : IM_COL32(255, 175, 20, 30), 4.0f);
        }

        const ImU32 text_col = is_active ? kGreenLitCore : ind_lit_core;
        const float text_y = row_pos.y + (item_h - track_text_h) * 0.5f;

        // Active Track Arrow indicator
        if (is_active) {
            const float arrow_y = row_pos.y + item_h * 0.5f;
            const ImVec2 t1(row_pos.x + 4.0f, arrow_y - 5.0f);
            const ImVec2 t2(row_pos.x + 11.0f, arrow_y);
            const ImVec2 t3(row_pos.x + 4.0f, arrow_y + 5.0f);
            child_draw_list->AddTriangleFilled(t1, t2, t3, kGreenLitCore);
            child_draw_list->AddTriangleFilled(t1, t2, t3, kGreenLitGlow);
        }

        // Track number (e.g. "01")
        char num_buf[8];
        std::snprintf(num_buf, sizeof(num_buf), "%02d", track.number);
        child_draw_list->AddText(ImVec2(row_pos.x + 18.0f, text_y), text_col, num_buf);

        // Track duration
        char time_buf[16];
        const int m = track.duration_seconds / 60;
        const int s = track.duration_seconds % 60;
        std::snprintf(time_buf, sizeof(time_buf), "%02d:%02d", m, s);
        const float time_w = ImGui::CalcTextSize(time_buf).x;
        const float time_x = row_end.x - time_w - 6.0f;
        child_draw_list->AddText(ImVec2(time_x, text_y), text_col, time_buf);

        // Track title: actual title when CDDB data is available, otherwise "Track 1 .. Track N"
        const std::string title_text = model.track_display_title(track_idx);
        const float title_x = row_pos.x + 75.0f;
        const float title_max_x = time_x - 10.0f;
        if (title_max_x > title_x) {
            child_draw_list->PushClipRect(ImVec2(title_x, row_pos.y),
                                          ImVec2(title_max_x, row_end.y), true);
            child_draw_list->AddText(ImVec2(title_x, text_y), text_col, title_text.c_str());
            child_draw_list->PopClipRect();
        }
    }

    if (!model.tracks().empty() && !model.is_eject_menu_open() && !ImGui::GetIO().WantTextInput &&
        current_track_num > 0 &&
        (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))) {
        model.play_track(current_track_num);
    }

    ImGui::EndChild();
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);

    // Restore cursor position below the widget and submit Dummy to define parent boundary
    ImGui::SetCursorScreenPos(ImVec2(screen_pos.x, display_end.y + 14.0f));
    ImGui::Dummy(ImVec2(widget_width, 0.0f));
}

} // namespace mycds::gui
