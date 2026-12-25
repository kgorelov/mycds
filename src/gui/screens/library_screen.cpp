#include "gui/screens/library_screen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "gui/artwork_draw.h"
#include "gui/cd_ui_style.h"
#include "gui/screens/eject_menu_common.h"

namespace mycds::gui {

void RenderLibraryScreen(GuiSessionState& session, bool just_entered, const UiTheme& theme) {
    auto& state = session.library_screen;
    auto& library = state.catalog;
    auto& model = session.model;

    auto load_library_entry = [&](const LibraryEntry& entry) {
        model.clear_playlist_queue();
        state.active_disc_uid = entry.discUid;
        session.disk_info_screen.info.sync_from_entry(&entry);

        std::shared_ptr<mycds::library::ILibrary> target_lib = state.active_library;
        if (!target_lib && !entry.libraryId.empty()) {
            if (auto* managed = state.manager.findById(entry.libraryId)) {
                target_lib = managed->library;
            }
        }
        if (entry.kind == mycds::library::DiscKind::Cdda && target_lib) {
            model.open_library_disc_async(
                std::move(target_lib),
                entry.discUid,
                std::nullopt,
                model.app_settings().auto_play_on_disc_load);
            model.close_eject_menu();
        } else {
            model.load_disc(entry.artist, entry.album, entry.tracks);
            model.set_has_cddb_data(true);
        }
    };

    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    ImGui::BeginChild("##LibRoot", ImVec2(0.0f, 0.0f), false,
                      ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoBackground);

    // Search + Library Filter + Genre Filter + Sort + View Toggle toolbar
    AppSettings settings = model.app_settings();
    const bool is_cover_view = (settings.library_view == LibraryViewMode::Covers);
    const auto& libs = state.manager.libraries();
    std::size_t enabled_lib_count = 0;
    for (const auto& m : libs) {
        if (m.config.enabled) {
            ++enabled_lib_count;
        }
    }
    const bool has_lib_selector = (enabled_lib_count > 1);
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float item_gap_x = ImGui::GetStyle().ItemSpacing.x;
    constexpr float kViewBtnW = 34.0f;
    const float view_btn_h = ImGui::GetFrameHeight();
    const bool wrap_toolbar = (avail_w < (has_lib_selector ? 760.0f : 600.0f));
    const float lib_w = has_lib_selector
        ? (wrap_toolbar
               ? std::max(100.0f, (avail_w - kViewBtnW - 3.0f * item_gap_x) * 0.34f)
               : 165.0f)
        : 0.0f;
    const float genre_w = wrap_toolbar
        ? (has_lib_selector
               ? std::max(95.0f, (avail_w - kViewBtnW - 3.0f * item_gap_x) * 0.31f)
               : std::max(110.0f, (avail_w - kViewBtnW - 2.0f * item_gap_x) * 0.45f))
        : 150.0f;
    const float sort_w = wrap_toolbar
        ? std::max(105.0f, avail_w - (has_lib_selector ? (lib_w + item_gap_x) : 0.0f) -
                               genre_w - kViewBtnW - 2.0f * item_gap_x)
        : 175.0f;
    const float search_w = wrap_toolbar
        ? avail_w
        : std::max(160.0f, avail_w - (has_lib_selector ? (lib_w + item_gap_x) : 0.0f) -
                               genre_w - sort_w - kViewBtnW - 3.0f * item_gap_x);

    if (just_entered) {
        ImGui::SetWindowFocus();
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(search_w);
    {
        ScopedSearchBarStyle search_style(theme);
        if (ImGui::InputTextWithHint("##LibSearch", "Search artist, album, or track...",
                                     state.search_buf, sizeof(state.search_buf))) {
            library.set_search_query(state.search_buf);
        }
    }

    if (!wrap_toolbar) {
        ImGui::SameLine();
    }
    if (has_lib_selector) {
        std::string preview = (state.selected_library_id == "__all__")
            ? "All Libraries"
            : library.library_name();
        if (!library.library_online() && state.selected_library_id != "__all__") {
            preview += " [Offline]";
        }
        ImGui::SetNextItemWidth(lib_w);
        if (ImGui::BeginCombo("##LibSelector", preview.c_str())) {
            if (ImGui::Selectable("All Libraries", state.selected_library_id == "__all__")) {
                session.select_managed_library("__all__");
            }
            for (const auto& m : libs) {
                if (!m.config.enabled) {
                    continue;
                }
                std::string label = m.config.displayName;
                if (!m.online) label += " [Offline]";
                const bool sel = (state.selected_library_id == m.config.libraryId);
                if (ImGui::Selectable(label.c_str(), sel)) {
                    session.select_managed_library(m.config.libraryId);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
    }

    const auto genres = library.available_genres();
    const std::string& active_genre = library.genre_filter();
    const char* genre_preview = active_genre.empty() ? "All Genres" : active_genre.c_str();
    ImGui::SetNextItemWidth(genre_w);
    if (ImGui::BeginCombo("##LibGenreFilter", genre_preview)) {
        if (ImGui::Selectable("All Genres", active_genre.empty())) {
            library.set_genre_filter("");
        }
        for (const auto& g : genres) {
            const bool selected = (active_genre == g);
            if (ImGui::Selectable(g.c_str(), selected)) {
                library.set_genre_filter(g);
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SameLine();
    const char* sort_labels[] = {
        "Sort: Relevance",
        "Sort: Year (Newest)",
        "Sort: Year (Oldest)",
        "Sort: Recently Added"
    };
    const int sort_idx = static_cast<int>(library.sort_mode());
    ImGui::SetNextItemWidth(sort_w);
    if (ImGui::BeginCombo("##LibSortMode", sort_labels[sort_idx])) {
        for (int i = 0; i < 4; ++i) {
            if (ImGui::Selectable(sort_labels[i], sort_idx == i)) {
                library.set_sort_mode(static_cast<LibrarySortMode>(i));
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SameLine();
    const ImVec2 view_btn_pos = ImGui::GetCursorScreenPos();
    const char* lib_view_tip = is_cover_view
        ? "View: Covers (click for List)"
        : "View: List (click for Covers)";
    if (RenderHardwareIconButton("##LibViewToggle", view_btn_pos,
                                 ImVec2(kViewBtnW, view_btn_h),
                                 is_cover_view ? NavButtonIcon::ViewIcons : NavButtonIcon::ViewList,
                                 lib_view_tip, theme, is_cover_view)) {
        settings.library_view = is_cover_view ? LibraryViewMode::List : LibraryViewMode::Covers;
        model.set_app_settings(settings);
        save_app_settings(default_settings_path(), settings);
    }

    if (!library.library_online() && !state.selected_library_id.empty() &&
        state.selected_library_id != "__all__") {
        ImGui::TextColored(ImVec4(0.95f, 0.70f, 0.25f, 1.0f), "Offline (showing cached metadata)");
    }

    ImGui::Spacing();

    const auto matches = library.filtered_entries();
    bool scroll_to_selection = false;
    if (!just_entered && !matches.empty() &&
        !ImGui::GetIO().KeyCtrl &&
        ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
        const std::optional<std::size_t> sel = library.selected_index();
        const std::size_t current_idx = sel.has_value()
            ? std::min(*sel, matches.size() - 1)
            : 0;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
            library.set_selected_index(sel.has_value() && current_idx > 0 ? current_idx - 1 : 0);
            scroll_to_selection = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
            library.set_selected_index(sel.has_value() ? std::min(current_idx + 1, matches.size() - 1) : 0);
            scroll_to_selection = true;
        } else if (sel.has_value() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))) {
            load_library_entry(*matches[current_idx]);
        }
    }

    const std::string query_lower = to_lower_utf8(library.search_query());
    const ImU32 kMatchGreenCol = theme.content.search_match_highlight;
    constexpr float kMinHorizontalSplitWidth = 680.0f;
    const bool use_vertical_layout = (avail_w < kMinHorizontalSplitWidth);

    constexpr float kMinCardW = 220.0f;
    constexpr float kCardGap = 14.0f;
    constexpr float kGridPadX = 10.0f;
    constexpr float kGridTopPad = 2.0f;

    const ImGuiStyle& style = ImGui::GetStyle();
    const float line_h = ImGui::GetTextLineHeight();
    float min_album_row_h = 2.0f * style.WindowPadding.y + line_h;
    if (is_cover_view) {
        const float est_grid_w = std::max(
            kMinCardW, avail_w - 2.0f * style.WindowPadding.x - 2.0f * kGridPadX);
        const int est_cols = std::max(
            1, static_cast<int>((est_grid_w + kCardGap) / (kMinCardW + kCardGap)));
        const float est_card_w = std::floor(
            (est_grid_w - static_cast<float>(est_cols - 1) * kCardGap) /
            static_cast<float>(est_cols));
        const float est_case_size = std::min(est_card_w, 220.0f);
        const float est_meta_h = (line_h + 2.0f) * 3.0f + 2.0f;
        const float est_card_h = est_case_size + 5.0f + est_meta_h;
        min_album_row_h = 2.0f * style.WindowPadding.y + kGridTopPad + est_card_h;
    }

    const float avail_body_h = ImGui::GetContentRegionAvail().y - 54.0f;
    const float list_gap_y = style.ItemSpacing.y;
    constexpr float kVerticalTrackListLines = 12.0f;
    const float vertical_tracks_h =
        2.0f * style.WindowPadding.y + kVerticalTrackListLines * (line_h + list_gap_y);
    const float split_albums_h = avail_body_h - list_gap_y - vertical_tracks_h;
    const LibraryEntry* selected_entry =
        (!matches.empty() && library.selected_index().has_value() && *library.selected_index() < matches.size())
        ? matches[*library.selected_index()]
        : nullptr;
    const bool show_track_list =
        (selected_entry != nullptr) &&
        (!use_vertical_layout || (split_albums_h >= min_album_row_h));

    const float total_body_h = std::max(
        (use_vertical_layout && show_track_list) ? 210.0f : 140.0f,
        avail_body_h);
    const float tracks_h = (use_vertical_layout && show_track_list)
        ? vertical_tracks_h
        : total_body_h;
    const float albums_h = (use_vertical_layout && show_track_list)
        ? std::max(min_album_row_h, total_body_h - list_gap_y - tracks_h)
        : total_body_h;
    const float max_horiz_tracks_w =
        ImGui::CalcTextSize("00. A Sensible Length Track Title Here  (00:00)").x +
        2.0f * style.WindowPadding.x + style.ScrollbarSize;
    const float default_horiz_albums_w = std::max(260.0f, avail_w * 0.54f);
    const float tracks_w = use_vertical_layout
        ? 0.0f
        : std::min(max_horiz_tracks_w, std::max(200.0f, avail_w - item_gap_x - default_horiz_albums_w));
    const float albums_w = (use_vertical_layout || !show_track_list)
        ? 0.0f
        : (avail_w - item_gap_x - tracks_w);

    // Matching albums list or cover grid
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.content.panel_child_bg);
    ImGui::BeginChild("##LibAlbumList", ImVec2(albums_w, albums_h), true,
                      ImGuiWindowFlags_NoNavInputs);
    {
        if (matches.empty()) {
            if (enabled_lib_count == 0) {
                ImGui::TextDisabled("No libraries are enabled. Enable or add a library in Settings.");
            } else {
                ImGui::TextDisabled("No albums match your search/filter criteria.");
            }
        } else if (is_cover_view) {
            const float avail_grid_w = std::max(kMinCardW, ImGui::GetContentRegionAvail().x - 2.0f * kGridPadX);
            const int cover_cols = std::max(
                1,
                static_cast<int>((avail_grid_w + kCardGap) / (kMinCardW + kCardGap))
            );
            const float card_w = std::floor(
                (avail_grid_w - static_cast<float>(cover_cols - 1) * kCardGap) / static_cast<float>(cover_cols)
            );
            const float case_size = std::min(card_w, 220.0f);
            const float meta_h = (line_h + 2.0f) * 3.0f + 2.0f;
            const float card_h = case_size + 5.0f + meta_h;

            const ImVec2 grid_origin = ImGui::GetCursorPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImU32 title_col = ImGui::ColorConvertFloat4ToU32(theme.content.text_accent);
            const ImU32 artist_col = theme.content.card_title;
            const ImU32 meta_col = theme.content.card_subtitle;

            for (std::size_t i = 0; i < matches.size(); ++i) {
                const auto* entry = matches[i];
                const bool is_selected =
                    library.selected_index().has_value() && (*library.selected_index() == i);
                const int col = static_cast<int>(i) % cover_cols;
                const int row = static_cast<int>(i) / cover_cols;

                ImGui::SetCursorPos(ImVec2(
                    grid_origin.x + kGridPadX + static_cast<float>(col) * (card_w + kCardGap),
                    grid_origin.y + kGridTopPad + static_cast<float>(row) * (card_h + kCardGap)
                ));
                const ImVec2 card_min = ImGui::GetCursorScreenPos();
                const ImVec2 card_max(card_min.x + card_w, card_min.y + card_h);

                ImGui::PushID(static_cast<int>(i));
                ImGui::InvisibleButton("##LibCoverCard", ImVec2(card_w, card_h));
                const bool hovered = ImGui::IsItemHovered();
                const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
                const bool double_clicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                ImGui::PopID();

                if (double_clicked) {
                    library.set_selected_index(i);
                    load_library_entry(*entry);
                } else if (clicked) {
                    if (is_selected) {
                        library.clear_selection();
                    } else {
                        library.set_selected_index(i);
                    }
                }
                if (is_selected && scroll_to_selection) {
                    ImGui::SetScrollHereY(0.5f);
                }

                const float case_x = card_min.x + (card_w - case_size) * 0.5f;
                const ImVec2 case_min(case_x, card_min.y);
                const ImVec2 case_max(case_x + case_size, card_min.y + case_size);
                const WidgetState card_state{.enabled = true, .hovered = hovered, .pressed = false, .active = is_selected};
                CachedTextureInfo cover_tex{};
                if (entry->hasFrontCover) {
                    const mycds::library::ILibrary* art_lib = state.active_library.get();
                    const mycds::library::LibraryMetadataCache* art_cache = state.active_cache.get();
                    if (!art_lib && !entry->libraryId.empty()) {
                        if (const auto* managed = state.manager.findById(entry->libraryId)) {
                            art_lib = managed->library.get();
                            art_cache = managed->cache.get();
                        }
                    }
                    if (art_lib != nullptr) {
                        cover_tex = state.artwork_textures.get_or_load(
                            art_lib,
                            art_cache,
                            entry->discUid,
                            mycds::library::ArtworkRole::FrontCover,
                            0,
                            mycds::library::ArtworkVariant::ThumbnailSmall);
                    }
                }
                if (cover_tex.valid()) {
                    dl->AddRectFilled(case_min, case_max, theme.content.cover_bg, 4.0f);
                    DrawCoverTextureFit(dl, cover_tex, case_min, case_max, 4.0f);
                    const ImU32 border_col = is_selected
                        ? ImGui::ColorConvertFloat4ToU32(theme.content.text_accent)
                        : (hovered ? theme.content.card_title : theme.content.cover_border);
                    dl->AddRect(case_min, case_max, border_col, 4.0f, 0, is_selected ? 2.2f : 1.2f);
                } else {
                    DrawJewelCasePlaceholder(dl, case_min, case_max, theme, card_state);
                }

                const ImVec2 text_clip_min(card_min.x, case_max.y + 5.0f);
                const ImVec2 text_clip_max(card_max.x, card_max.y);
                dl->PushClipRect(text_clip_min, text_clip_max, true);

                ImVec2 line1_pos(text_clip_min.x, text_clip_min.y);
                DrawHighlightedText(dl, line1_pos, entry->album, query_lower, title_col, kMatchGreenCol);

                ImVec2 line2_pos(text_clip_min.x, text_clip_min.y + line_h + 2.0f);
                DrawHighlightedText(dl, line2_pos, entry->artist, query_lower, artist_col, kMatchGreenCol);

                char meta_buf[64];
                std::snprintf(meta_buf, sizeof(meta_buf), "%d  |  %s", entry->year, entry->genre.c_str());
                ImVec2 line3_pos(text_clip_min.x, text_clip_min.y + (line_h + 2.0f) * 2.0f);
                DrawHighlightedText(dl, line3_pos, meta_buf, "", meta_col, kMatchGreenCol);

                dl->PopClipRect();
            }

            const int total_rows = (static_cast<int>(matches.size()) + cover_cols - 1) / cover_cols;
            ImGui::SetCursorPos(ImVec2(
                grid_origin.x,
                grid_origin.y + kGridTopPad + static_cast<float>(total_rows) * (card_h + kCardGap)
            ));
            ImGui::Dummy(ImVec2(1.0f, 1.0f));
        } else {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImU32 text_col = ImGui::GetColorU32(ImGuiCol_Text);
            for (std::size_t i = 0; i < matches.size(); ++i) {
                const auto* entry = matches[i];
                const bool is_selected =
                    library.selected_index().has_value() && (*library.selected_index() == i);
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Selectable("##LibAlbumRow", is_selected, ImGuiSelectableFlags_AllowDoubleClick)) {
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        library.set_selected_index(i);
                        load_library_entry(*entry);
                    } else if (is_selected) {
                        library.clear_selection();
                    } else {
                        library.set_selected_index(i);
                    }
                }
                if (is_selected && scroll_to_selection) {
                    ImGui::SetScrollHereY(0.5f);
                }
                ImGui::PopID();

                ImVec2 text_pos = ImGui::GetItemRectMin();
                DrawHighlightedText(dl, text_pos, entry->artist, query_lower, text_col, kMatchGreenCol);
                DrawHighlightedText(dl, text_pos, " - ", "", text_col, kMatchGreenCol);
                DrawHighlightedText(dl, text_pos, entry->album, query_lower, text_col, kMatchGreenCol);
                char meta_buf[96];
                std::snprintf(meta_buf, sizeof(meta_buf), " (%d) [%s]", entry->year, entry->genre.c_str());
                DrawHighlightedText(dl, text_pos, meta_buf, "", text_col, kMatchGreenCol);
            }
        }
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_None) &&
            !ImGui::IsAnyItemHovered() &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            library.clear_selection();
        }
    }
    ImGui::EndChild();

    selected_entry =
        (!matches.empty() && library.selected_index().has_value() && *library.selected_index() < matches.size())
        ? matches[*library.selected_index()]
        : nullptr;

    if (show_track_list) {
        if (!use_vertical_layout) {
            ImGui::SameLine();
        }

        ImGui::BeginChild("##LibTrackPreview", ImVec2(tracks_w, tracks_h), true);
        {
            if (!selected_entry) {
                ImGui::TextDisabled("Select an album to preview tracks.");
            } else {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImU32 title_col = ImGui::ColorConvertFloat4ToU32(theme.content.text_accent);
                const ImU32 sub_col = ImGui::ColorConvertFloat4ToU32(theme.content.text_secondary);
                const ImU32 text_col = ImGui::GetColorU32(ImGuiCol_Text);

                {
                    const ImVec2 line_pos = ImGui::GetCursorScreenPos();
                    ImVec2 text_pos = line_pos;
                    DrawHighlightedText(dl, text_pos, selected_entry->album, query_lower, title_col, kMatchGreenCol);
                    ImGui::Dummy(ImVec2(std::max(1.0f, text_pos.x - line_pos.x), line_h));
                }
                {
                    const ImVec2 line_pos = ImGui::GetCursorScreenPos();
                    ImVec2 text_pos = line_pos;
                    DrawHighlightedText(dl, text_pos, selected_entry->artist, query_lower, sub_col, kMatchGreenCol);
                    char info_buf[96];
                    std::snprintf(info_buf, sizeof(info_buf), " (%d)  |  Added: %s",
                                  selected_entry->year, selected_entry->addedDate.c_str());
                    DrawHighlightedText(dl, text_pos, info_buf, "", sub_col, kMatchGreenCol);
                    ImGui::Dummy(ImVec2(std::max(1.0f, text_pos.x - line_pos.x), line_h));
                }

                ImGui::Separator();
                ImGui::Spacing();
                for (const auto& trk : selected_entry->tracks) {
                    const ImVec2 line_pos = ImGui::GetCursorScreenPos();
                    ImVec2 text_pos = line_pos;
                    char prefix_buf[16];
                    std::snprintf(prefix_buf, sizeof(prefix_buf), "%02d. ", trk.number);
                    const std::string dur = "  (" + FormatDurationMmSs(trk.duration_seconds) + ")";
                    DrawHighlightedText(dl, text_pos, prefix_buf, "", text_col, kMatchGreenCol);
                    DrawHighlightedText(dl, text_pos, trk.title, query_lower, text_col, kMatchGreenCol);
                    DrawHighlightedText(dl, text_pos, dur, "", text_col, kMatchGreenCol);
                    ImGui::Dummy(ImVec2(std::max(1.0f, text_pos.x - line_pos.x), line_h));
                }
            }
        }
        ImGui::EndChild();
    }
    ImGui::PopStyleColor();

    ImGui::Spacing();
    const ImVec2 load_pos = ImGui::GetCursorScreenPos();
    if (RenderHardwareTextButton("##BtnLoadLibAlbum", "Load Album", load_pos, ImVec2(170.0f, 38.0f),
                                 theme, false, selected_entry != nullptr)) {
        load_library_entry(*selected_entry);
    }
    ImGui::SetCursorScreenPos(ImVec2(load_pos.x, load_pos.y + 42.0f));
    ImGui::Dummy(ImVec2(1.0f, 1.0f));
    ImGui::EndChild();
    ImGui::PopFont();
}

} // namespace mycds::gui
