#include "gui/screens/disk_info_screen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "gui/artwork_draw.h"
#include "gui/cd_ui_style.h"
#include "gui/screens/eject_menu_common.h"
#include "library/disc_enrichment.hpp"

namespace mycds::gui {

void RenderDiskInfoScreen(GuiSessionState& session, const UiTheme& theme) {
    auto& state = session.disk_info_screen;
    auto& info_state = state.info;
    auto& model = session.model;

    const LibraryEntry* matched_entry = nullptr;
    if (!session.library_screen.active_disc_uid.empty()) {
        matched_entry = session.library_screen.catalog.find_by_disc_uid(
            session.library_screen.active_disc_uid);
        if (matched_entry != nullptr &&
            (to_lower_utf8(matched_entry->artist) != to_lower_utf8(model.artist_name()) ||
             to_lower_utf8(matched_entry->album) != to_lower_utf8(model.album_title()))) {
            matched_entry = nullptr;
        }
    }
    if (matched_entry == nullptr) {
        matched_entry = session.library_screen.catalog.find_by_album(
            model.artist_name(), model.album_title());
    }
    info_state.sync_from_entry(matched_entry);

    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float avail_h = ImGui::GetContentRegionAvail().y;
    constexpr float kMinSplitWidth = 720.0f;
    const bool use_vertical_tabs = (avail_w < kMinSplitWidth);

    const bool use_enrichment = (matched_entry == nullptr && session.cached_enrichment_ &&
                                 !session.cached_enrichment_toc_sig_.empty());

    auto render_album_header = [&]() {
        ImGui::TextColored(theme.content.text_accent, "%s", model.album_title().c_str());
        std::optional<int> release_year =
            info_state.release_year_for_album(model.artist_name(), model.album_title());
        if (!release_year.has_value() && use_enrichment) {
            release_year = session.cached_enrichment_->discMetadata.releaseYear;
        }
        if (release_year.has_value()) {
            ImGui::Text("Artist: %s  |  Released: %d", model.artist_name().c_str(), *release_year);
        } else {
            ImGui::Text("Artist: %s  |  Released: Unknown", model.artist_name().c_str());
        }
        ImGui::Spacing();
    };

    auto render_cover_viewer = [&](float region_w, float region_h) {
        std::vector<InlayImageSlot> enriched_slots;
        if (use_enrichment && !session.cached_enrichment_->artworks.empty()) {
            enriched_slots.reserve(session.cached_enrichment_->artworks.size());
            for (const auto& art : session.cached_enrichment_->artworks) {
                enriched_slots.push_back(InlayImageSlot{
                    .label = art.label.empty() ? "Artwork" : art.label,
                    .subtitle = art.subtitle,
                    .role = art.role,
                    .index = art.index,
                });
            }
        }
        const auto& slots = !enriched_slots.empty() ? enriched_slots : info_state.inlay_slots();
        const std::size_t inlay_idx = !enriched_slots.empty()
            ? (state.enriched_inlay_index % enriched_slots.size())
            : info_state.active_inlay_index();
        const InlayImageSlot& active_slot = slots[inlay_idx];

        constexpr float kBtnW = 42.0f;
        constexpr float kBtnH = 34.0f;
        constexpr float kBtnGap = 14.0f;
        constexpr float kControlsReserveH = 52.0f;

        const float max_art_w = std::max(140.0f, region_w - 8.0f);
        const float max_art_h = std::max(140.0f, region_h - kControlsReserveH);
        const float art_size = std::min(max_art_w, max_art_h);

        const ImVec2 cursor_start = ImGui::GetCursorScreenPos();
        const float art_x = cursor_start.x + (region_w - art_size) * 0.5f;
        const ImVec2 art_min(art_x, cursor_start.y);
        const ImVec2 art_max(art_x + art_size, art_min.y + art_size);
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        const auto& content = theme.content;

        draw_list->AddRectFilled(art_min, art_max, content.cover_bg, 4.0f);

        CachedTextureInfo art_tex{};
        if (use_enrichment && !enriched_slots.empty()) {
            const auto& art = session.cached_enrichment_->artworks[inlay_idx];
            if (!art.data.empty()) {
                const std::string key =
                    "enrich:" + session.cached_enrichment_toc_sig_ + ":" +
                    std::to_string(static_cast<int>(art.role)) + ":" +
                    std::to_string(art.index);
                art_tex = session.library_screen.artwork_textures.get_or_load_bytes(key, art.data);
            }
        } else if (matched_entry != nullptr) {
            const mycds::library::ILibrary* art_lib = session.library_screen.active_library.get();
            const mycds::library::LibraryMetadataCache* art_cache = session.library_screen.active_cache.get();
            if (!art_lib && !matched_entry->libraryId.empty()) {
                if (const auto* managed = session.library_screen.manager.findById(matched_entry->libraryId)) {
                    art_lib = managed->library.get();
                    art_cache = managed->cache.get();
                }
            }
            if (art_lib != nullptr) {
                art_tex = session.library_screen.artwork_textures.get_or_load(
                    art_lib,
                    art_cache,
                    matched_entry->discUid,
                    active_slot.role,
                    active_slot.index,
                    mycds::library::ArtworkVariant::ThumbnailMedium);
            }
        }
        if (art_tex.valid()) {
            DrawCoverTextureFit(draw_list, art_tex, art_min, art_max, 4.0f);
        } else {
            const float disc_radius = std::max(36.0f, art_size * 0.34f);
            const ImVec2 disc_center(art_min.x + art_size * 0.5f, art_min.y + art_size * 0.5f);
            DrawStylizedOpticalDisc(draw_list, disc_center, disc_radius, theme, WidgetState{}, false);
        }
        draw_list->AddRect(art_min, art_max, content.cover_border, 4.0f, 0, 1.5f);

        char slot_badge[64];
        std::snprintf(slot_badge, sizeof(slot_badge), "%zu / %zu: %s",
                      inlay_idx + 1, slots.size(), active_slot.label.c_str());
        draw_list->PushClipRect(art_min, art_max, true);
        draw_list->AddText(ImVec2(art_min.x + 12.0f, art_min.y + 10.0f),
                           theme.controls.icon_accent.active, slot_badge);
        draw_list->AddText(ImVec2(art_min.x + 12.0f, art_max.y - 28.0f),
                           content.card_subtitle, active_slot.subtitle.c_str());
        draw_list->PopClipRect();

        ImGui::Dummy(ImVec2(region_w, art_size + 8.0f));

        const float total_nav_w = 2.0f * kBtnW + kBtnGap;
        const ImVec2 nav_row_pos = ImGui::GetCursorScreenPos();
        const float nav_start_x = cursor_start.x + (region_w - total_nav_w) * 0.5f;
        if (RenderHardwareIconButton("##InlayPrev", ImVec2(nav_start_x, nav_row_pos.y),
                                     ImVec2(kBtnW, kBtnH), NavButtonIcon::Prev, "Previous inlay", theme)) {
            if (!enriched_slots.empty()) {
                state.enriched_inlay_index =
                    (state.enriched_inlay_index + enriched_slots.size() - 1U) % enriched_slots.size();
            } else {
                info_state.prev_inlay();
            }
        }
        if (RenderHardwareIconButton("##InlayNext", ImVec2(nav_start_x + kBtnW + kBtnGap, nav_row_pos.y),
                                     ImVec2(kBtnW, kBtnH), NavButtonIcon::Next, "Next inlay", theme)) {
            if (!enriched_slots.empty()) {
                state.enriched_inlay_index = (state.enriched_inlay_index + 1U) % enriched_slots.size();
            } else {
                info_state.next_inlay();
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(cursor_start.x, nav_row_pos.y + kBtnH + 4.0f));
        ImGui::Dummy(ImVec2(1.0f, 1.0f));
    };

    auto render_album_info = [&]() {
        std::vector<EditorialSource> sources;
        if (use_enrichment && !session.cached_enrichment_->editorialArticles.empty()) {
            sources.reserve(session.cached_enrichment_->editorialArticles.size());
            for (const auto& ed : session.cached_enrichment_->editorialArticles) {
                sources.push_back(EditorialSource{
                    .sourceName = ed.sourceName,
                    .text = ed.text,
                });
            }
        } else {
            sources = info_state.editorial_sources_for_album(
                model.artist_name(), model.album_title());
        }
        for (std::size_t i = 0; i < sources.size(); ++i) {
            if (i > 0) {
                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();
            }
            ImGui::TextColored(theme.content.text_accent, "%s",
                               sources[i].sourceName.c_str());
            ImGui::Spacing();
            ImGui::TextWrapped("%s", sources[i].text.c_str());
        }
    };

    auto render_tracks_info = [&]() {
        const auto& tracks = model.tracks();
        int total_seconds = 0;
        for (const auto& trk : tracks) {
            total_seconds += std::max(0, trk.duration_seconds);
        }
        const std::string total_dur = FormatDurationMmSs(total_seconds);
        ImGui::TextColored(theme.content.text_accent,
                           "Tracklist (%zu tracks, Total %s)", tracks.size(), total_dur.c_str());
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::BeginTable("##DiskInfoTrackTable", 3,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 36.0f);
            ImGui::TableSetupColumn("Title", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Duration", ImGuiTableColumnFlags_WidthFixed, 72.0f);
            ImGui::TableHeadersRow();

            for (const auto& trk : tracks) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Text("%02d", trk.number);

                ImGui::TableSetColumnIndex(1);
                const std::string title = trk.title.empty()
                    ? ("Track " + std::to_string(trk.number))
                    : trk.title;
                ImGui::TextUnformatted(title.c_str());

                ImGui::TableSetColumnIndex(2);
                const std::string dur = FormatDurationMmSs(trk.duration_seconds);
                ImGui::TextUnformatted(dur.c_str());
            }
            ImGui::EndTable();
        }
    };

    if (use_vertical_tabs) {
        render_album_header();

        constexpr float kTabGap = 8.0f;
        const float tab_w = std::max(90.0f, std::floor((avail_w - 2.0f * kTabGap) / 3.0f));
        const ImVec2 tab_pos = ImGui::GetCursorScreenPos();
        if (RenderHardwareTextButton("##InfoTabCover", "Cover",
                                     tab_pos, ImVec2(tab_w, 36.0f), theme, state.narrow_tab == 0)) {
            state.narrow_tab = 0;
        }
        if (RenderHardwareTextButton("##InfoTabAlbum", "Album Info",
                                     ImVec2(tab_pos.x + tab_w + kTabGap, tab_pos.y),
                                     ImVec2(tab_w, 36.0f), theme, state.narrow_tab == 1)) {
            state.narrow_tab = 1;
        }
        if (RenderHardwareTextButton("##InfoTabTracks", "Tracks Info",
                                     ImVec2(tab_pos.x + 2.0f * (tab_w + kTabGap), tab_pos.y),
                                     ImVec2(tab_w, 36.0f), theme, state.narrow_tab == 2)) {
            state.narrow_tab = 2;
        }
        ImGui::SetCursorScreenPos(ImVec2(tab_pos.x, tab_pos.y + 46.0f));

        if (state.narrow_tab == 0) {
            const float rem_h = std::max(190.0f, ImGui::GetContentRegionAvail().y);
            ImGui::BeginChild("##DiskInfoCoverTab", ImVec2(0.0f, rem_h), false,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            render_cover_viewer(avail_w, rem_h);
            ImGui::EndChild();
        } else {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.content.panel_child_bg);
            ImGui::BeginChild("##DiskInfoTabContent", ImVec2(0.0f, 0.0f), true);
            if (state.narrow_tab == 1) {
                render_album_info();
            } else {
                render_tracks_info();
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
        }
    } else {
        const float header_h = 2.0f * ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
        const float max_square_h = std::max(140.0f, avail_h - header_h - 52.0f);
        const float left_col_w = std::clamp(max_square_h + 8.0f, 240.0f, std::max(240.0f, avail_w * 0.44f));

        ImGui::BeginChild("##DiskInfoLeft", ImVec2(left_col_w, avail_h), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        {
            render_album_header();
            render_cover_viewer(left_col_w, ImGui::GetContentRegionAvail().y);
        }
        ImGui::EndChild();

        ImGui::SameLine(0.0f, 16.0f);

        ImGui::BeginChild("##DiskInfoRight", ImVec2(0.0f, avail_h), false);
        {
            const ImVec2 tab_pos = ImGui::GetCursorScreenPos();
            const std::size_t active_tab = info_state.active_source_index() % 2;

            if (RenderHardwareTextButton("##InfoTabAlbum", "Album Info",
                                         tab_pos, ImVec2(160.0f, 36.0f), theme, active_tab == 0)) {
                info_state.set_active_source_index(0);
            }
            if (RenderHardwareTextButton("##InfoTabTracks", "Tracks Info",
                                         ImVec2(tab_pos.x + 170.0f, tab_pos.y), ImVec2(160.0f, 36.0f), theme, active_tab == 1)) {
                info_state.set_active_source_index(1);
            }
            ImGui::SetCursorScreenPos(ImVec2(tab_pos.x, tab_pos.y + 46.0f));

            ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.content.panel_child_bg);
            ImGui::BeginChild("##DiskInfoTabContent", ImVec2(0.0f, 0.0f), true);
            {
                if (active_tab == 0) {
                    render_album_info();
                } else {
                    render_tracks_info();
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
        }
        ImGui::EndChild();
    }

    ImGui::PopFont();
}

} // namespace mycds::gui
