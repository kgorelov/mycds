#include "gui/screens/cd_load_screen.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "gui/artwork_draw.h"
#include "gui/cd_ui_style.h"
#include "gui/screens/eject_menu_common.h"

namespace mycds::gui {

void RenderCdLoadScreen(GuiSessionState& session, const UiTheme& theme) {
    auto& state = session.cd_screen;
    auto& model = session.model;

    auto refresh_drives = [&]() {
        state.drives = mycds::enumerate_cd_drives();
        if (state.selected_index >= static_cast<int>(state.drives.size())) {
            state.selected_index = 0;
        }
    };

    auto load_drive = [&](const mycds::CdDriveInfo& drv) {
        session.persistent.last_cd_rom = drv.devicePath;
        session.save_persistent_state();
        session.library_screen.active_disc_uid.clear();
        session.disk_info_screen.enriched_inlay_index = 0;
        state.status_message.clear();
        state.status_is_error = false;
        model.open_source_async(AsyncOpenRequest{
            .path = drv.devicePath,
            .is_device = true,
            .auto_play = model.app_settings().auto_play_on_disc_load,
        });
        model.close_eject_menu();
    };

    if (!state.initialized) {
        state.initialized = true;
        refresh_drives();
        const std::string& last_cd = session.persistent.last_cd_rom;
        if (!last_cd.empty()) {
            for (int i = 0; i < static_cast<int>(state.drives.size()); ++i) {
                if (state.drives[static_cast<std::size_t>(i)].devicePath == last_cd) {
                    state.selected_index = i;
                    break;
                }
            }
        }
    }

    ImGui::TextColored(theme.content.text_section_header,
                       "Select an optical CD drive present in the system:");
    ImGui::Spacing();

    const ImVec2 refresh_pos = ImGui::GetCursorScreenPos();
    if (RenderHardwareTextButton("##RefreshDrives", "Refresh Drives", refresh_pos, ImVec2(170.0f, 34.0f), theme)) {
        refresh_drives();
        state.status_message.clear();
        state.status_is_error = false;
    }
    ImGui::SetCursorScreenPos(ImVec2(refresh_pos.x, refresh_pos.y + 42.0f));
    ImGui::Dummy(ImVec2(1.0f, 4.0f));

    // Recessed drive icons grid area
    const float list_height = std::max(180.0f, ImGui::GetContentRegionAvail().y - 90.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.content.panel_child_bg);
    ImGui::BeginChild("##CdDriveList", ImVec2(0.0f, list_height), true);
    {
        if (state.drives.empty()) {
            ImGui::Spacing();
            ImGui::TextColored(theme.content.text_warning,
                               "No optical CD drives detected on this system.");
            ImGui::TextDisabled("Connect a drive or click 'Refresh Drives' to scan again.");
        } else {
            constexpr float kCardWidth = 192.0f;
            constexpr float kCardHeight = 186.0f;
            constexpr float kCardGap = 16.0f;
            constexpr float kGridPad = 12.0f;

            const float avail_w = ImGui::GetContentRegionAvail().x;
            const int cols = std::max(
                1,
                static_cast<int>((avail_w - 2.0f * kGridPad + kCardGap) / (kCardWidth + kCardGap))
            );
            const ImVec2 grid_origin = ImGui::GetCursorPos();
            ImDrawList* draw_list = ImGui::GetWindowDrawList();
            ImFont* font = ImGui::GetFont();
            const float base_font_sz = ImGui::GetFontSize();

            for (int i = 0; i < static_cast<int>(state.drives.size()); ++i) {
                const auto& drv = state.drives[static_cast<std::size_t>(i)];
                const bool is_selected = (state.selected_index == i);
                const int col = i % cols;
                const int row = i / cols;

                ImGui::SetCursorPos(ImVec2(
                    grid_origin.x + kGridPad + static_cast<float>(col) * (kCardWidth + kCardGap),
                    grid_origin.y + kGridPad + static_cast<float>(row) * (kCardHeight + kCardGap)
                ));

                const ImVec2 card_min = ImGui::GetCursorScreenPos();
                const ImVec2 card_max(card_min.x + kCardWidth, card_min.y + kCardHeight);

                ImGui::PushID(i);
                ImGui::InvisibleButton("##DriveIconCard", ImVec2(kCardWidth, kCardHeight));
                const bool hovered = ImGui::IsItemHovered();
                const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
                const bool double_clicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                ImGui::PopID();

                if (clicked) {
                    state.selected_index = i;
                    state.status_message.clear();
                    state.status_is_error = false;
                    session.persistent.last_cd_rom = drv.devicePath;
                    session.save_persistent_state();
                }
                if (double_clicked && drv.hasDisc) {
                    state.selected_index = i;
                    load_drive(drv);
                }

                const WidgetState card_state{.enabled = true, .hovered = hovered, .pressed = false, .active = is_selected};
                const auto& content = theme.content;
                draw_list->AddRectFilled(card_min, card_max, content.card_bg.resolve(card_state), 6.0f);

                if (is_selected) {
                    DrawDiffusedRectOutline(draw_list, card_min, card_max, 6.0f,
                                            theme.controls.icon_accent.hovered, 1.5f, true, theme);
                } else {
                    draw_list->AddRect(card_min, card_max, content.card_border.resolve(card_state), 6.0f, 0, 1.0f);
                }

                const ImVec2 icon_center(card_min.x + kCardWidth * 0.5f, card_min.y + 62.0f);
                DrawCdRomDriveIcon(draw_list, icon_center, drv.hasDisc, theme, card_state);

                const float text_box_x = card_min.x + 10.0f;
                const float text_box_w = kCardWidth - 20.0f;

                const ImU32 dev_col = is_selected
                    ? theme.controls.icon_accent.active
                    : content.card_title;
                DrawCenteredText(draw_list, font, base_font_sz * 1.08f,
                                 text_box_x, text_box_w, card_min.y + 116.0f,
                                 dev_col, drv.devicePath);

                std::string hw_name = drv.vendor;
                if (!drv.model.empty()) {
                    if (!hw_name.empty()) {
                        hw_name += ' ';
                    }
                    hw_name += drv.model;
                }
                if (!hw_name.empty()) {
                    DrawCenteredText(draw_list, font, base_font_sz * 0.90f,
                                     text_box_x, text_box_w, card_min.y + 138.0f,
                                     content.card_subtitle,
                                     hw_name);
                }

                if (drv.hasDisc) {
                    const std::string dur = FormatDurationMmSs(drv.totalSeconds);
                    char disc_summary[64];
                    std::snprintf(disc_summary, sizeof(disc_summary), "%d tracks  %s",
                                  drv.trackCount, dur.c_str());
                    DrawCenteredText(draw_list, font, base_font_sz * 0.92f,
                                     text_box_x, text_box_w, card_min.y + 159.0f,
                                     ImGui::ColorConvertFloat4ToU32(content.text_success),
                                     disc_summary);
                } else {
                    DrawCenteredText(draw_list, font, base_font_sz * 0.90f,
                                     text_box_x, text_box_w, card_min.y + 159.0f,
                                     content.card_meta,
                                     drv.statusText);
                }

                if (hovered) {
                    std::string tip = drv.devicePath;
                    if (!hw_name.empty()) {
                        tip += "\n" + hw_name;
                    }
                    tip += "\nStatus: " + drv.statusText;
                    if (drv.hasDisc) {
                        tip += " (" + std::to_string(drv.trackCount) + " tracks, " +
                               FormatDurationMmSs(drv.totalSeconds) + ")";
                    }
                    ImGui::SetTooltip("%s", tip.c_str());
                }
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::Spacing();
    if (!state.status_message.empty()) {
        const ImVec4 col = state.status_is_error
            ? theme.content.text_error
            : theme.content.text_success;
        ImGui::TextColored(col, "%s", state.status_message.c_str());
    } else {
        ImGui::Dummy(ImVec2(1.0f, ImGui::GetTextLineHeight()));
    }
    ImGui::Spacing();

    const bool has_valid_drive = !state.drives.empty() &&
        state.selected_index >= 0 &&
        state.selected_index < static_cast<int>(state.drives.size());
    const bool can_load = has_valid_drive && state.drives[static_cast<std::size_t>(state.selected_index)].hasDisc;

    const ImVec2 btn_row_pos = ImGui::GetCursorScreenPos();
    if (RenderHardwareTextButton("##BtnLoadCd", "Load Disc", btn_row_pos, ImVec2(160.0f, 38.0f), theme, false, can_load)) {
        load_drive(state.drives[static_cast<std::size_t>(state.selected_index)]);
    }

    if (RenderHardwareTextButton("##BtnEjectTray", "Eject Tray",
                                 ImVec2(btn_row_pos.x + 176.0f, btn_row_pos.y),
                                 ImVec2(160.0f, 38.0f), theme, false, has_valid_drive)) {
        const auto& drv = state.drives[static_cast<std::size_t>(state.selected_index)];
        session.persistent.last_cd_rom = drv.devicePath;
        session.save_persistent_state();
        model.eject_disc();
        if (mycds::eject_cd_drive(drv.devicePath)) {
            state.status_message = "Ejected tray: " + drv.devicePath;
            state.status_is_error = false;
            refresh_drives();
        } else {
            state.status_message = "Could not eject tray: " + drv.devicePath;
            state.status_is_error = true;
        }
    }

    ImGui::SetCursorScreenPos(ImVec2(btn_row_pos.x, btn_row_pos.y + 42.0f));
    ImGui::Dummy(ImVec2(1.0f, 1.0f));
}

} // namespace mycds::gui
