#include "cd_eject_menu_widget.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "cd_brushed_metal.h"
#include "cd_ui_style.h"
#include "eject_menu_state.h"
#include "domain/audio_format.hpp"
#include "source/image_source.hpp"
#include "source/physical_cd_source.hpp"

namespace mycds::gui {

namespace {

struct NavItem {
    EjectMenuScreen screen;
    const char* id;
    const char* label;
    const char* title;
};

constexpr NavItem kNavItems[] = {
    {EjectMenuScreen::Cd, "##NavCd", "CD", "LOAD FROM PHYSICAL CD DRIVE"},
    {EjectMenuScreen::ImageFile, "##NavImageFile", "Image/File", "LOAD DISC IMAGE (.CUE / .TOC)"},
    {EjectMenuScreen::Library, "##NavLibrary", "Library", "CD LIBRARY"},
    {EjectMenuScreen::DiskInfo, "##NavDiskInfo", "Disc Info", "DISC INFORMATION & ARTWORK"},
    {EjectMenuScreen::Settings, "##NavSettings", "Settings", "PROGRAM SETTINGS"},
    {EjectMenuScreen::About, "##NavAbout", "About", "ABOUT MYCDS"},
};

const char* ScreenTitle(EjectMenuScreen screen) {
    for (const auto& item : kNavItems) {
        if (item.screen == screen) {
            return item.title;
        }
    }
    return "EJECT MENU";
}

PersistentUiState& GetPersistentUiState() {
    static PersistentUiState s_state = load_ui_state(default_ui_state_path());
    return s_state;
}

void SavePersistentUiState() {
    save_ui_state(default_ui_state_path(), GetPersistentUiState());
}

void DrawCornerScrews(ImDrawList* draw_list, const ImVec2& min_pos, const ImVec2& max_pos) {
    DrawChassisScrew(draw_list, ImVec2(min_pos.x + 10.0f, min_pos.y + 10.0f));
    DrawChassisScrew(draw_list, ImVec2(max_pos.x - 10.0f, min_pos.y + 10.0f));
    DrawChassisScrew(draw_list, ImVec2(min_pos.x + 10.0f, max_pos.y - 10.0f));
    DrawChassisScrew(draw_list, ImVec2(max_pos.x - 10.0f, max_pos.y - 10.0f));
}

ImVec4 EjectChildBgColor() {
    return IsLightTheme()
        ? ImVec4(0.90f, 0.92f, 0.95f, 0.94f)
        : ImVec4(0.06f, 0.07f, 0.08f, 0.90f);
}

ImVec4 EjectAccentColor() {
    return IsLightTheme()
        ? ImVec4(0.04f, 0.34f, 0.78f, 1.0f)
        : ImVec4(0.0f, 0.90f, 1.0f, 1.0f);
}

ImVec4 EjectSectionHeaderColor() {
    return IsLightTheme()
        ? ImVec4(0.14f, 0.18f, 0.26f, 1.0f)
        : ImVec4(0.78f, 0.82f, 0.88f, 1.0f);
}

std::string FormatDurationMmSs(int total_seconds) {
    const int mins = std::max(0, total_seconds) / 60;
    const int secs = std::max(0, total_seconds) % 60;
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", mins, secs);
    return std::string(buf);
}

std::string FormatFileSize(std::uintmax_t bytes) {
    char buf[32];
    if (bytes < 1024) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024 * 1024) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    return std::string(buf);
}

std::string EllipsizeText(ImFont* font, float font_size, const std::string& text, float max_width) {
    if (!font || text.empty() || max_width <= 0.0f) {
        return text;
    }
    if (font->CalcTextSizeA(font_size, 10000.0f, 0.0f, text.c_str()).x <= max_width) {
        return text;
    }
    const char* ellipsis = "...";
    const float ellipsis_w = font->CalcTextSizeA(font_size, 10000.0f, 0.0f, ellipsis).x;
    if (ellipsis_w >= max_width) {
        return ellipsis;
    }

    std::size_t len = text.size();
    while (len > 0) {
        const std::string candidate = text.substr(0, len) + ellipsis;
        if (font->CalcTextSizeA(font_size, 10000.0f, 0.0f, candidate.c_str()).x <= max_width) {
            return candidate;
        }
        --len;
    }
    return ellipsis;
}

void DrawCenteredText(ImDrawList* draw_list, ImFont* font, float font_size,
                      float box_x, float box_w, float y, ImU32 col, const std::string& text) {
    if (!draw_list || !font || text.empty()) {
        return;
    }
    const std::string fitted = EllipsizeText(font, font_size, text, box_w);
    const ImVec2 sz = font->CalcTextSizeA(font_size, 10000.0f, 0.0f, fitted.c_str());
    const float x = box_x + std::max(0.0f, (box_w - sz.x) * 0.5f);
    draw_list->AddText(font, font_size, ImVec2(x, y), col, fitted.c_str());
}

void DrawCdRomDriveIcon(ImDrawList* draw_list, const ImVec2& center,
                        bool has_disc, bool is_selected, bool hovered) {
    if (!draw_list) {
        return;
    }

    const bool light = IsLightTheme();
    const auto& pal = GetThemePalette();

    // Large optical disc positioned above/entering the drive bezel
    const ImVec2 disc_center(center.x, center.y - 10.0f);
    constexpr float kDiscRadius = 38.0f;

    if (has_disc) {
        const ImU32 disc_fill = light
            ? (is_selected ? IM_COL32(204, 226, 248, 250)
                           : (hovered ? IM_COL32(220, 232, 246, 248) : IM_COL32(228, 236, 245, 245)))
            : (is_selected ? IM_COL32(36, 56, 68, 245)
                           : (hovered ? IM_COL32(44, 54, 66, 240) : IM_COL32(36, 42, 52, 235)));
        const ImU32 disc_rim = is_selected
            ? pal.accent_glow_core
            : (hovered ? pal.accent_bright
                       : (light ? IM_COL32(60, 135, 215, 220) : IM_COL32(0, 195, 230, 210)));

        draw_list->AddCircleFilled(disc_center, kDiscRadius, disc_fill, 48);

        // Specular sheen lines across the optical surface
        const ImU32 sheen_col = light
            ? IM_COL32(255, 255, 255, 160)
            : (is_selected ? IM_COL32(160, 245, 255, 70) : IM_COL32(140, 225, 245, 45));
        draw_list->AddLine(ImVec2(disc_center.x - 24.0f, disc_center.y - 22.0f),
                           ImVec2(disc_center.x - 8.0f, disc_center.y - 7.0f), sheen_col, 5.0f);
        draw_list->AddLine(ImVec2(disc_center.x + 8.0f, disc_center.y + 7.0f),
                           ImVec2(disc_center.x + 24.0f, disc_center.y + 22.0f), sheen_col, 5.0f);

        draw_list->AddCircle(disc_center, kDiscRadius, disc_rim, 48, is_selected ? 2.0f : 1.6f);
        draw_list->AddCircle(disc_center, kDiscRadius * 0.68f,
                             light ? IM_COL32(90, 155, 220, 120) : IM_COL32(0, 185, 220, 85), 36, 1.0f);
        draw_list->AddCircle(disc_center, kDiscRadius * 0.34f,
                             light ? IM_COL32(65, 135, 210, 175) : IM_COL32(130, 215, 235, 160), 28, 1.2f);
    } else {
        // Dimmed/ghosted disc silhouette for empty drives
        draw_list->AddCircleFilled(disc_center, kDiscRadius,
                                   light ? IM_COL32(216, 222, 232, 195) : IM_COL32(22, 25, 30, 185), 48);
        draw_list->AddCircle(disc_center, kDiscRadius,
                             light ? IM_COL32(142, 152, 168, 170) : IM_COL32(82, 90, 104, 130), 48, 1.4f);
        draw_list->AddCircle(disc_center, kDiscRadius * 0.68f,
                             light ? IM_COL32(158, 168, 182, 120) : IM_COL32(65, 72, 84, 70), 36, 1.0f);
        draw_list->AddCircle(disc_center, kDiscRadius * 0.34f,
                             light ? IM_COL32(142, 152, 168, 145) : IM_COL32(82, 90, 104, 110), 28, 1.1f);
    }

    // Center spindle hole
    draw_list->AddCircleFilled(disc_center, kDiscRadius * 0.14f, pal.socket_bg, 20);
    draw_list->AddCircle(disc_center, kDiscRadius * 0.14f,
                         has_disc
                             ? (light ? IM_COL32(70, 140, 215, 200) : IM_COL32(130, 220, 240, 180))
                             : (light ? IM_COL32(135, 144, 158, 165) : IM_COL32(85, 92, 104, 140)),
                         20, 1.1f);

    // Optical drive front bezel / tray unit overlapping the bottom of the disc
    const ImVec2 drive_min(center.x - 46.0f, center.y + 20.0f);
    const ImVec2 drive_max(center.x + 46.0f, center.y + 44.0f);
    DrawHardwareButtonSocket(draw_list,
                             ImVec2(drive_min.x - 2.0f, drive_min.y - 2.0f),
                             ImVec2(drive_max.x + 2.0f, drive_max.y + 2.0f));
    DrawButtonBrushedFace(draw_list, drive_min, drive_max, hovered, false);

    // Recessed disc tray slot
    draw_list->AddRectFilled(ImVec2(drive_min.x + 8.0f, drive_min.y + 6.0f),
                             ImVec2(drive_max.x - 8.0f, drive_min.y + 10.0f),
                             light ? IM_COL32(64, 70, 82, 255) : IM_COL32(10, 12, 15, 255), 1.5f);

    // Drive status LED on bottom-left of bezel
    const ImVec2 led_pos(drive_min.x + 13.0f, drive_max.y - 7.0f);
    if (has_disc) {
        draw_list->AddCircleFilled(led_pos, 4.5f, IM_COL32(45, 230, 100, 65), 12);
        draw_list->AddCircleFilled(led_pos, 2.3f, IM_COL32(70, 245, 120, 255), 12);
    } else {
        draw_list->AddCircleFilled(led_pos, 2.2f, IM_COL32(95, 102, 114, 190), 12);
    }

    // Small eject button detail on bottom-right of bezel
    const ImVec2 ej_min(drive_max.x - 19.0f, drive_max.y - 9.0f);
    const ImVec2 ej_max(drive_max.x - 9.0f, drive_max.y - 5.0f);
    draw_list->AddRectFilled(ej_min, ej_max,
                             light ? IM_COL32(174, 180, 192, 255) : IM_COL32(44, 48, 56, 255), 1.0f);
    draw_list->AddRect(ej_min, ej_max,
                       light ? IM_COL32(115, 124, 138, 200) : IM_COL32(120, 128, 142, 160), 1.0f);
}

void RenderCdLoadScreen(CdDisplayModel& model) {
    struct CdScreenState {
        bool initialized{false};
        std::vector<mycds::CdDriveInfo> drives{};
        int selected_index{0};
        std::string status_message{};
        bool status_is_error{false};
    };
    static CdScreenState state;

    auto refresh_drives = [&]() {
        state.drives = mycds::enumerate_cd_drives();
        if (state.selected_index >= static_cast<int>(state.drives.size())) {
            state.selected_index = 0;
        }
    };

    auto load_drive = [&](const mycds::CdDriveInfo& drv) {
        GetPersistentUiState().last_cd_rom = drv.devicePath;
        SavePersistentUiState();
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
        const std::string& last_cd = GetPersistentUiState().last_cd_rom;
        if (!last_cd.empty()) {
            for (int i = 0; i < static_cast<int>(state.drives.size()); ++i) {
                if (state.drives[static_cast<std::size_t>(i)].devicePath == last_cd) {
                    state.selected_index = i;
                    break;
                }
            }
        }
    }

    ImGui::TextColored(EjectSectionHeaderColor(),
                       "Select an optical CD drive present in the system:");
    ImGui::Spacing();

    const ImVec2 refresh_pos = ImGui::GetCursorScreenPos();
    if (RenderHardwareTextButton("##RefreshDrives", "Refresh Drives", refresh_pos, ImVec2(170.0f, 34.0f))) {
        refresh_drives();
        state.status_message.clear();
        state.status_is_error = false;
    }
    ImGui::SetCursorScreenPos(ImVec2(refresh_pos.x, refresh_pos.y + 42.0f));
    ImGui::Dummy(ImVec2(1.0f, 4.0f));

    // Recessed drive icons grid area
    const float list_height = std::max(180.0f, ImGui::GetContentRegionAvail().y - 90.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, EjectChildBgColor());
    ImGui::BeginChild("##CdDriveList", ImVec2(0.0f, list_height), true);
    {
        if (state.drives.empty()) {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.85f, 0.65f, 0.25f, 1.0f),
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
                    GetPersistentUiState().last_cd_rom = drv.devicePath;
                    SavePersistentUiState();
                }
                if (double_clicked && drv.hasDisc) {
                    state.selected_index = i;
                    load_drive(drv);
                }

                // Card background and selection frame
                const bool light = IsLightTheme();
                const auto& pal = GetThemePalette();
                const ImU32 card_bg = light
                    ? (is_selected ? IM_COL32(218, 234, 252, 245)
                                   : (hovered ? IM_COL32(236, 241, 248, 245) : IM_COL32(246, 248, 252, 240)))
                    : (is_selected ? IM_COL32(20, 30, 38, 240)
                                   : (hovered ? IM_COL32(24, 28, 34, 230) : IM_COL32(16, 18, 22, 220)));
                draw_list->AddRectFilled(card_min, card_max, card_bg, 6.0f);

                if (is_selected) {
                    DrawDiffusedRectOutline(draw_list, card_min, card_max, 6.0f, pal.accent_bright, 1.5f, true);
                } else {
                    const ImU32 border_col = light
                        ? (hovered ? IM_COL32(85, 145, 220, 210) : IM_COL32(174, 182, 196, 200))
                        : (hovered ? IM_COL32(95, 115, 135, 180) : IM_COL32(48, 52, 60, 160));
                    draw_list->AddRect(card_min, card_max, border_col, 6.0f, 0, 1.0f);
                }

                // Big CD-ROM icon in upper section of card
                const ImVec2 icon_center(card_min.x + kCardWidth * 0.5f, card_min.y + 62.0f);
                DrawCdRomDriveIcon(draw_list, icon_center, drv.hasDisc, is_selected, hovered);

                // Device name and details underneath the icon
                const float text_box_x = card_min.x + 10.0f;
                const float text_box_w = kCardWidth - 20.0f;

                const ImU32 dev_col = is_selected
                    ? pal.accent_glow_core
                    : (light ? IM_COL32(28, 34, 46, 255) : IM_COL32(226, 232, 242, 255));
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
                                     light ? IM_COL32(78, 88, 104, 235) : IM_COL32(150, 160, 175, 230),
                                     hw_name);
                }

                if (drv.hasDisc) {
                    const std::string dur = FormatDurationMmSs(drv.totalSeconds);
                    char disc_summary[64];
                    std::snprintf(disc_summary, sizeof(disc_summary), "%d tracks  %s",
                                  drv.trackCount, dur.c_str());
                    DrawCenteredText(draw_list, font, base_font_sz * 0.92f,
                                     text_box_x, text_box_w, card_min.y + 159.0f,
                                     light ? IM_COL32(16, 140, 62, 255) : IM_COL32(64, 230, 102, 255),
                                     disc_summary);
                } else {
                    DrawCenteredText(draw_list, font, base_font_sz * 0.90f,
                                     text_box_x, text_box_w, card_min.y + 159.0f,
                                     light ? IM_COL32(96, 106, 122, 225) : IM_COL32(130, 138, 150, 220),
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
            ? ImVec4(1.0f, 0.38f, 0.35f, 1.0f)
            : ImVec4(0.25f, 0.90f, 0.45f, 1.0f);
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
    if (RenderHardwareTextButton("##BtnLoadCd", "Load Disc", btn_row_pos, ImVec2(160.0f, 38.0f), false, can_load)) {
        load_drive(state.drives[static_cast<std::size_t>(state.selected_index)]);
    }

    if (RenderHardwareTextButton("##BtnEjectTray", "Eject Tray",
                                 ImVec2(btn_row_pos.x + 176.0f, btn_row_pos.y),
                                 ImVec2(160.0f, 38.0f), false, has_valid_drive)) {
        const auto& drv = state.drives[static_cast<std::size_t>(state.selected_index)];
        GetPersistentUiState().last_cd_rom = drv.devicePath;
        SavePersistentUiState();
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

struct ScopedSearchBarStyle {
    ScopedSearchBarStyle() {
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.5f);
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.18f, 0.72f, 0.95f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.08f, 0.11f, 0.14f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.10f, 0.15f, 0.20f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.12f, 0.18f, 0.25f, 1.0f));
    }
    ~ScopedSearchBarStyle() {
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar(1);
    }
};

enum class NavButtonIcon {
    Home,
    Root,
    Up,
    Prev,
    Next,
    Refresh,
    ViewList,
    ViewIcons,
    CdDisc,
    Folder,
    Library,
    DiscInfo,
    Settings,
    About,
    Back
};

void DrawNavButtonIcon(ImDrawList* draw_list, const ImVec2& center, NavButtonIcon icon,
                       ImU32 col, bool is_bright) {
    if (!draw_list) {
        return;
    }
    const float t = 1.8f;
    switch (icon) {
        case NavButtonIcon::Home: {
            // Roof chevron + house body
            DrawDiffusedLine(draw_list, ImVec2(center.x - 8.5f, center.y - 0.5f),
                             ImVec2(center.x, center.y - 8.0f), col, t, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x, center.y - 8.0f),
                             ImVec2(center.x + 8.5f, center.y - 0.5f), col, t, is_bright);
            DrawDiffusedRectOutline(draw_list, ImVec2(center.x - 5.5f, center.y - 0.5f),
                                    ImVec2(center.x + 5.5f, center.y + 7.5f), 1.0f, col, 1.5f, is_bright);
            break;
        }
        case NavButtonIcon::Root: {
            // Forward slash "/" with subtle base bar
            DrawDiffusedLine(draw_list, ImVec2(center.x - 4.0f, center.y + 7.5f),
                             ImVec2(center.x + 4.5f, center.y - 7.5f), col, 2.2f, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 7.0f, center.y + 7.5f),
                             ImVec2(center.x + 7.0f, center.y + 7.5f), col, 1.3f, is_bright);
            break;
        }
        case NavButtonIcon::Up: {
            // Upward arrow
            DrawDiffusedLine(draw_list, ImVec2(center.x, center.y + 7.0f),
                             ImVec2(center.x, center.y - 5.5f), col, t, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 5.5f, center.y - 0.5f),
                             ImVec2(center.x, center.y - 6.5f), col, t, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x + 5.5f, center.y - 0.5f),
                             ImVec2(center.x, center.y - 6.5f), col, t, is_bright);
            break;
        }
        case NavButtonIcon::Prev: {
            // Left chevron (<)
            DrawDiffusedLine(draw_list, ImVec2(center.x + 3.5f, center.y - 6.5f),
                             ImVec2(center.x - 3.5f, center.y), col, t, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 3.5f, center.y),
                             ImVec2(center.x + 3.5f, center.y + 6.5f), col, t, is_bright);
            break;
        }
        case NavButtonIcon::Next: {
            // Right chevron (>)
            DrawDiffusedLine(draw_list, ImVec2(center.x - 3.5f, center.y - 6.5f),
                             ImVec2(center.x + 3.5f, center.y), col, t, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x + 3.5f, center.y),
                             ImVec2(center.x - 3.5f, center.y + 6.5f), col, t, is_bright);
            break;
        }
        case NavButtonIcon::Refresh: {
            // Circular arc + arrowhead
            constexpr float kR = 6.8f;
            constexpr float kStart = 0.35f;
            constexpr float kEnd = 5.15f;
            draw_list->PathClear();
            draw_list->PathArcTo(center, kR, kStart, kEnd, 18);
            draw_list->PathStroke(col, ImDrawFlags_None, 1.8f);
            const ImVec2 tip(center.x + std::cos(kEnd) * kR, center.y + std::sin(kEnd) * kR);
            DrawDiffusedTriangle(draw_list,
                                 ImVec2(tip.x + 3.5f, tip.y + 1.0f),
                                 ImVec2(tip.x - 2.5f, tip.y - 3.5f),
                                 ImVec2(tip.x - 2.0f, tip.y + 3.5f),
                                 col, is_bright);
            break;
        }
        case NavButtonIcon::ViewList: {
            for (int row = -1; row <= 1; ++row) {
                const float y = center.y + static_cast<float>(row) * 5.0f;
                draw_list->AddRectFilled(ImVec2(center.x - 8.0f, y - 1.2f),
                                         ImVec2(center.x - 5.5f, y + 1.2f), col);
                DrawDiffusedLine(draw_list, ImVec2(center.x - 3.0f, y),
                                 ImVec2(center.x + 8.0f, y), col, 1.6f, is_bright);
            }
            break;
        }
        case NavButtonIcon::ViewIcons: {
            const float s = 5.2f;
            const float g = 2.0f;
            for (int r = 0; r < 2; ++r) {
                for (int c = 0; c < 2; ++c) {
                    const float x0 = center.x - s - g * 0.5f + static_cast<float>(c) * (s + g);
                    const float y0 = center.y - s - g * 0.5f + static_cast<float>(r) * (s + g);
                    DrawDiffusedRectOutline(draw_list, ImVec2(x0, y0), ImVec2(x0 + s, y0 + s),
                                            1.0f, col, 1.4f, is_bright);
                }
            }
            break;
        }
        case NavButtonIcon::CdDisc: {
            draw_list->AddCircle(center, 9.0f, col, 28, 1.8f);
            draw_list->AddCircle(center, 3.0f, col, 16, 1.5f);
            break;
        }
        case NavButtonIcon::Folder: {
            DrawDiffusedRectOutline(draw_list, ImVec2(center.x - 8.5f, center.y - 4.0f),
                                    ImVec2(center.x + 8.5f, center.y + 7.0f), 1.5f, col, 1.6f, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 8.5f, center.y - 4.0f),
                             ImVec2(center.x - 8.5f, center.y - 7.5f), col, 1.6f, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 8.5f, center.y - 7.5f),
                             ImVec2(center.x - 1.5f, center.y - 7.5f), col, 1.6f, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 1.5f, center.y - 7.5f),
                             ImVec2(center.x + 1.0f, center.y - 4.0f), col, 1.6f, is_bright);
            break;
        }
        case NavButtonIcon::Library: {
            // Three vertical media/book spines
            for (int i = -1; i <= 1; ++i) {
                const float x = center.x + static_cast<float>(i) * 5.5f;
                DrawDiffusedRectOutline(draw_list, ImVec2(x - 1.8f, center.y - 7.5f),
                                        ImVec2(x + 1.8f, center.y + 7.5f), 0.8f, col, 1.4f, is_bright);
            }
            break;
        }
        case NavButtonIcon::DiscInfo: {
            draw_list->AddCircle(center, 9.0f, col, 28, 1.6f);
            draw_list->AddCircleFilled(ImVec2(center.x, center.y - 4.0f), 1.3f, col, 10);
            DrawDiffusedLine(draw_list, ImVec2(center.x, center.y - 1.0f),
                             ImVec2(center.x, center.y + 5.5f), col, 1.8f, is_bright);
            break;
        }
        case NavButtonIcon::Settings: {
            // Three horizontal EQ/slider bars with staggered knobs
            const float knob_x[3] = {-3.5f, 4.0f, -1.5f};
            for (int r = 0; r < 3; ++r) {
                const float y = center.y + static_cast<float>(r - 1) * 5.5f;
                DrawDiffusedLine(draw_list, ImVec2(center.x - 8.5f, y),
                                 ImVec2(center.x + 8.5f, y), col, 1.4f, is_bright);
                draw_list->AddRectFilled(ImVec2(center.x + knob_x[r] - 2.0f, y - 2.5f),
                                         ImVec2(center.x + knob_x[r] + 2.0f, y + 2.5f), col, 1.0f);
            }
            break;
        }
        case NavButtonIcon::About: {
            // Compact info card icon
            DrawDiffusedRectOutline(draw_list, ImVec2(center.x - 8.0f, center.y - 7.0f),
                                    ImVec2(center.x + 8.0f, center.y + 7.0f), 2.0f, col, 1.5f, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 4.5f, center.y - 2.0f),
                             ImVec2(center.x + 4.5f, center.y - 2.0f), col, 1.5f, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 4.5f, center.y + 2.5f),
                             ImVec2(center.x + 2.5f, center.y + 2.5f), col, 1.5f, is_bright);
            break;
        }
        case NavButtonIcon::Back: {
            // Leftward return arrow
            DrawDiffusedLine(draw_list, ImVec2(center.x + 7.5f, center.y),
                             ImVec2(center.x - 5.5f, center.y), col, t, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 1.0f, center.y - 5.5f),
                             ImVec2(center.x - 7.0f, center.y), col, t, is_bright);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 1.0f, center.y + 5.5f),
                             ImVec2(center.x - 7.0f, center.y), col, t, is_bright);
            break;
        }
    }
}

bool RenderHardwareNavButton(const char* str_id, const ImVec2& pos, const ImVec2& size,
                             NavButtonIcon icon, const char* label, const char* tooltip,
                             bool is_active = false, bool enabled = true) {
    ImDrawList* draw_list = ImGui::GetWindowDrawList();

    ImGui::SetCursorScreenPos(pos);
    ImGui::InvisibleButton(str_id, size);
    const bool hovered = enabled && ImGui::IsItemHovered();
    const bool pressed = enabled && ImGui::IsItemActive();

    const ImVec2 socket_min(pos.x - 2.0f, pos.y - 2.0f);
    const ImVec2 socket_max(pos.x + size.x + 2.0f, pos.y + size.y + 2.0f);
    DrawHardwareButtonSocket(draw_list, socket_min, socket_max);

    const ImVec2 offset = pressed ? ImVec2(1.5f, 1.5f) : ImVec2(0.0f, 0.0f);
    const ImVec2 b_min(pos.x + offset.x, pos.y + offset.y);
    const ImVec2 b_max(pos.x + size.x + offset.x, pos.y + size.y + offset.y);
    DrawButtonBrushedFace(draw_list, b_min, b_max, hovered, pressed);

    const auto& pal = GetThemePalette();
    const bool has_label = (label != nullptr && label[0] != '\0');
    if (is_active) {
        const ImVec2 bar_min(b_min.x + (has_label ? 6.0f : 4.0f),
                             b_min.y + (has_label ? 8.0f : 7.0f));
        const ImVec2 bar_max(b_min.x + (has_label ? 10.0f : 7.5f),
                             b_max.y - (has_label ? 8.0f : 7.0f));
        DrawDiffusedRect(draw_list, bar_min, bar_max, has_label ? 1.5f : 1.2f,
                         pal.accent_glow_core, true);
    }

    const ImU32 col = !enabled
        ? pal.accent_disabled
        : ((is_active || pressed)
            ? pal.accent_glow_core
            : (hovered ? pal.accent_bright : (IsLightTheme() ? pal.accent_muted : IM_COL32(110, 210, 235, 235))));
    const bool is_bright = enabled && (is_active || hovered || pressed);
    const float mid_y = (b_min.y + b_max.y) * 0.5f;

    if (has_label) {
        const ImVec2 icon_center(b_min.x + 28.0f, mid_y);
        DrawNavButtonIcon(draw_list, icon_center, icon, col, is_bright);

        constexpr float kBtnFontSize = 18.0f;
        ImFont* font = ImGui::GetFont();
        const ImVec2 text_size = font->CalcTextSizeA(kBtnFontSize, 10000.0f, 0.0f, label);
        const ImVec2 text_pos(b_min.x + 48.0f, mid_y - text_size.y * 0.5f);
        DrawHardwareButtonLabel(draw_list, label, text_pos, col, is_active, is_bright, kBtnFontSize);
    } else {
        const ImVec2 center((b_min.x + b_max.x) * 0.5f, mid_y);
        DrawNavButtonIcon(draw_list, center, icon, col, is_bright);
    }

    if (tooltip && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tooltip);
    }
    return enabled && ImGui::IsItemClicked(ImGuiMouseButton_Left);
}

bool RenderHardwareIconButton(const char* str_id, const ImVec2& pos, const ImVec2& size,
                              NavButtonIcon icon, const char* tooltip,
                              bool is_active = false, bool enabled = true) {
    return RenderHardwareNavButton(str_id, pos, size, icon, nullptr, tooltip, is_active, enabled);
}

void DrawBrowserEntryIcon(ImDrawList* draw_list, const ImVec2& center,
                          bool is_parent, bool is_dir, bool is_image,
                          bool is_selected, bool hovered) {
    if (!draw_list) {
        return;
    }

    const bool light = IsLightTheme();
    const auto& pal = GetThemePalette();

    if (is_parent || is_dir) {
        const ImU32 fill_col = light
            ? (is_parent ? IM_COL32(198, 222, 246, 245) : IM_COL32(248, 222, 152, 245))
            : (is_parent ? IM_COL32(36, 52, 66, 235) : IM_COL32(62, 50, 24, 235));
        const ImU32 rim_col = light
            ? (is_parent
                ? (is_selected ? pal.accent_glow_core : IM_COL32(48, 128, 210, 235))
                : (is_selected ? pal.accent_glow_core
                               : (hovered ? IM_COL32(185, 130, 24, 255) : IM_COL32(168, 118, 28, 235))))
            : (is_parent
                ? (is_selected ? kColCyanGlowCore : IM_COL32(100, 200, 235, 220))
                : (is_selected ? kColCyanGlowCore
                               : (hovered ? IM_COL32(250, 205, 95, 240) : IM_COL32(230, 180, 72, 220))));

        // Folder tab + body
        const ImVec2 tab_min(center.x - 24.0f, center.y - 18.0f);
        const ImVec2 tab_max(center.x - 4.0f, center.y - 11.0f);
        draw_list->AddRectFilled(tab_min, tab_max, fill_col, 3.0f, ImDrawFlags_RoundCornersTop);
        draw_list->AddRect(tab_min, tab_max, rim_col, 3.0f, ImDrawFlags_RoundCornersTop, 1.4f);

        const ImVec2 body_min(center.x - 24.0f, center.y - 12.0f);
        const ImVec2 body_max(center.x + 24.0f, center.y + 18.0f);
        draw_list->AddRectFilled(body_min, body_max, fill_col, 4.0f);
        draw_list->AddRect(body_min, body_max, rim_col, 4.0f, 0, is_selected ? 2.0f : 1.5f);

        if (is_parent) {
            // Upward arrow inside parent folder
            DrawDiffusedLine(draw_list, ImVec2(center.x, center.y + 10.0f),
                             ImVec2(center.x, center.y - 3.0f), rim_col, 2.0f, is_selected);
            DrawDiffusedLine(draw_list, ImVec2(center.x - 6.0f, center.y + 2.0f),
                             ImVec2(center.x, center.y - 4.0f), rim_col, 2.0f, is_selected);
            DrawDiffusedLine(draw_list, ImVec2(center.x + 6.0f, center.y + 2.0f),
                             ImVec2(center.x, center.y - 4.0f), rim_col, 2.0f, is_selected);
        }
        return;
    }

    if (is_image) {
        // Optical disc icon for .cue / .toc images
        constexpr float kR = 22.0f;
        const ImU32 rim = is_selected
            ? pal.accent_glow_core
            : (hovered ? pal.accent_bright
                       : (light ? IM_COL32(48, 128, 210, 235) : IM_COL32(0, 200, 235, 220)));
        draw_list->AddCircleFilled(center, kR,
                                   light ? IM_COL32(220, 232, 246, 248) : IM_COL32(30, 48, 60, 240), 36);
        const ImU32 sheen_col = light ? IM_COL32(255, 255, 255, 160) : IM_COL32(150, 240, 255, 65);
        draw_list->AddLine(ImVec2(center.x - 13.0f, center.y - 12.0f),
                           ImVec2(center.x - 4.0f, center.y - 4.0f), sheen_col, 3.5f);
        draw_list->AddLine(ImVec2(center.x + 4.0f, center.y + 4.0f),
                           ImVec2(center.x + 13.0f, center.y + 12.0f), sheen_col, 3.5f);
        draw_list->AddCircle(center, kR, rim, 36, is_selected ? 2.0f : 1.6f);
        draw_list->AddCircle(center, kR * 0.65f,
                             light ? IM_COL32(80, 148, 218, 130) : IM_COL32(0, 180, 215, 90), 28, 1.0f);
        draw_list->AddCircle(center, kR * 0.32f,
                             light ? IM_COL32(60, 130, 205, 185) : IM_COL32(140, 220, 240, 170), 20, 1.1f);
        draw_list->AddCircleFilled(center, kR * 0.14f, pal.socket_bg, 16);
        return;
    }

    // Generic file document icon with folded corner
    const ImVec2 doc_min(center.x - 16.0f, center.y - 21.0f);
    const ImVec2 doc_max(center.x + 16.0f, center.y + 21.0f);
    const ImU32 rim = is_selected
        ? pal.accent_glow_core
        : (light ? IM_COL32(118, 128, 144, 220) : IM_COL32(130, 140, 155, 190));
    const ImU32 doc_line_col = light ? IM_COL32(138, 148, 164, 200) : IM_COL32(120, 130, 145, 150);
    draw_list->AddRectFilled(doc_min, doc_max,
                             light ? IM_COL32(236, 240, 247, 245) : IM_COL32(28, 32, 38, 225), 3.0f);
    draw_list->AddRect(doc_min, doc_max, rim, 3.0f, 0, is_selected ? 1.8f : 1.3f);
    draw_list->AddLine(ImVec2(doc_min.x + 6.0f, center.y - 6.0f),
                     ImVec2(doc_max.x - 6.0f, center.y - 6.0f), doc_line_col, 1.4f);
    draw_list->AddLine(ImVec2(doc_min.x + 6.0f, center.y + 1.0f),
                     ImVec2(doc_max.x - 6.0f, center.y + 1.0f), doc_line_col, 1.4f);
    draw_list->AddLine(ImVec2(doc_min.x + 6.0f, center.y + 8.0f),
                     ImVec2(doc_max.x - 10.0f, center.y + 8.0f), doc_line_col, 1.4f);
}

void RenderImageFileScreen(CdDisplayModel& model, bool just_entered) {
    static FileBrowserState browser = []() {
        std::error_code ec;
        const std::string& saved_dir = GetPersistentUiState().last_visited_dir;
        if (!saved_dir.empty() && std::filesystem::is_directory(saved_dir, ec)) {
            return FileBrowserState(saved_dir);
        }
        return FileBrowserState();
    }();
    static char path_buf[512] = "";
    static std::filesystem::path synced_dir;
    static bool parent_selected = false;

    if (synced_dir != browser.current_dir()) {
        const bool user_navigated = !synced_dir.empty();
        synced_dir = browser.current_dir();
        std::snprintf(path_buf, sizeof(path_buf), "%s", synced_dir.string().c_str());
        parent_selected = false;
        if (user_navigated) {
            GetPersistentUiState().last_visited_dir = synced_dir.string();
            SavePersistentUiState();
        }
    }

    auto try_load_selected = [&](const std::filesystem::path& file_path) {
        browser.clear_error_message();
        model.open_source_async(AsyncOpenRequest{
            .path = file_path.string(),
            .is_device = false,
            .auto_play = model.app_settings().auto_play_on_disc_load,
        });
        model.close_eject_menu();
    };

    const bool has_parent = browser.current_dir().has_parent_path() &&
        browser.current_dir().parent_path() != browser.current_dir();
    AppSettings settings = model.app_settings();
    const bool is_icon_view = (settings.file_browser_view == FileBrowserViewMode::Icons);

    // Navigation bar: Load Image (first on left), Home, Root, Up, Refresh, View Toggle, Show all files
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const ImVec2 nav_pos = ImGui::GetCursorScreenPos();
    const bool can_load = !browser.selected_file().empty();
    constexpr float kLoadBtnW = 142.0f;
    constexpr float kIconBtnW = 36.0f;
    constexpr float kIconBtnH = 32.0f;
    constexpr float kIconGap = 6.0f;

    float cur_x = nav_pos.x;
    if (RenderHardwareTextButton("##BtnLoadImage", "Load Image",
                                 ImVec2(cur_x, nav_pos.y), ImVec2(kLoadBtnW, kIconBtnH),
                                 false, can_load)) {
        try_load_selected(browser.selected_file());
    }
    cur_x += kLoadBtnW + 12.0f;

    if (RenderHardwareIconButton("##ImgHome", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Home, "Home directory")) {
        if (const char* home = std::getenv("HOME")) {
            browser.navigate_to(home);
            parent_selected = false;
        }
        ImGui::SetWindowFocus("##ImageBrowserList");
    }
    cur_x += kIconBtnW + kIconGap;

    if (RenderHardwareIconButton("##ImgRoot", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Root, "Root (/)")) {
        browser.navigate_to("/");
        parent_selected = false;
        ImGui::SetWindowFocus("##ImageBrowserList");
    }
    cur_x += kIconBtnW + kIconGap;

    if (RenderHardwareIconButton("##ImgUp", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Up,
                                 "Parent directory (..)", false, has_parent)) {
        browser.navigate_up();
        parent_selected = false;
        ImGui::SetWindowFocus("##ImageBrowserList");
    }
    cur_x += kIconBtnW + kIconGap;

    if (RenderHardwareIconButton("##ImgRefresh", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Refresh, "Refresh")) {
        browser.refresh();
        parent_selected = false;
        ImGui::SetWindowFocus("##ImageBrowserList");
    }
    cur_x += kIconBtnW + 12.0f;

    const char* view_tip = is_icon_view
        ? "View: Icons (click for List)"
        : "View: List (click for Icons)";
    if (RenderHardwareIconButton("##ImgViewToggle", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH),
                                 is_icon_view ? NavButtonIcon::ViewIcons : NavButtonIcon::ViewList,
                                 view_tip, is_icon_view)) {
        settings.file_browser_view = is_icon_view ? FileBrowserViewMode::List : FileBrowserViewMode::Icons;
        model.set_app_settings(settings);
        save_app_settings(default_settings_path(), settings);
        ImGui::SetWindowFocus("##ImageBrowserList");
    }
    cur_x += kIconBtnW + 14.0f;

    ImGui::SetCursorScreenPos(ImVec2(cur_x, nav_pos.y + 5.0f));
    bool show_all = browser.show_all_files();
    if (ImGui::Checkbox("Show all files", &show_all)) {
        browser.set_show_all_files(show_all);
        parent_selected = false;
        ImGui::SetWindowFocus("##ImageBrowserList");
    }

    ImGui::SetCursorScreenPos(ImVec2(nav_pos.x, nav_pos.y + 42.0f));

    // Path input bar
    ImGui::SetNextItemWidth(std::max(180.0f, avail_w - 86.0f));
    {
        ScopedSearchBarStyle search_style;
        if (ImGui::InputText("##BrowserPath", path_buf, sizeof(path_buf), ImGuiInputTextFlags_EnterReturnsTrue)) {
            browser.navigate_to(std::filesystem::path(path_buf));
            parent_selected = false;
            ImGui::SetWindowFocus("##ImageBrowserList");
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Go", ImVec2(72.0f, 0.0f))) {
        browser.navigate_to(std::filesystem::path(path_buf));
        parent_selected = false;
        ImGui::SetWindowFocus("##ImageBrowserList");
    }

    // Active substring filter bar (shown when typing in the file browser)
    if (!browser.filter_query().empty()) {
        ImGui::TextColored(EjectAccentColor(), "Filter: \"%s\"",
                           browser.filter_query().c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear")) {
            browser.clear_filter_query();
            parent_selected = false;
            ImGui::SetWindowFocus("##ImageBrowserList");
        }
    } else {
        ImGui::Spacing();
    }

    // Directory & file list / icon grid (larger font + full keyboard navigation)
    const float list_height = std::max(160.0f, ImGui::GetContentRegionAvail().y - 34.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, EjectChildBgColor());
    ImGui::BeginChild("##ImageBrowserList", ImVec2(0.0f, list_height), true,
                      ImGuiWindowFlags_NoNavInputs);
    {
        if (just_entered) {
            ImGui::SetWindowFocus();
        }

        constexpr float kCardW = 148.0f;
        constexpr float kCardH = 126.0f;
        constexpr float kCardGap = 12.0f;
        constexpr float kGridPad = 12.0f;
        const int icon_cols = std::max(
            1,
            static_cast<int>((ImGui::GetContentRegionAvail().x - 2.0f * kGridPad + kCardGap) / (kCardW + kCardGap))
        );

        const auto& entries = browser.entries();
        ImGuiIO& io = ImGui::GetIO();
        bool scroll_to_selection = false;
        if (!just_entered && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !io.WantTextInput) {
            auto move_step = [&](int step) {
                if (entries.empty()) {
                    if (has_parent) {
                        parent_selected = true;
                    }
                    return;
                }
                if (parent_selected) {
                    if (step > 0) {
                        parent_selected = false;
                        const int target = std::clamp(step - 1, 0, static_cast<int>(entries.size()) - 1);
                        browser.select_entry(static_cast<std::size_t>(target));
                    }
                } else {
                    const int cur = browser.selected_index().has_value()
                        ? static_cast<int>(*browser.selected_index())
                        : 0;
                    if (cur + step < 0 && has_parent) {
                        parent_selected = true;
                    } else {
                        browser.move_selection(step);
                    }
                }
                scroll_to_selection = true;
            };

            if (io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
                browser.navigate_up();
                parent_selected = false;
                scroll_to_selection = true;
            } else if (is_icon_view && ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
                move_step(-1);
            } else if (is_icon_view && ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
                move_step(1);
            } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
                move_step(is_icon_view ? -icon_cols : -1);
            } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
                move_step(is_icon_view ? icon_cols : 1);
            } else if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) {
                move_step(is_icon_view ? -(icon_cols * 3) : -10);
            } else if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) {
                move_step(is_icon_view ? (icon_cols * 3) : 10);
            } else if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) {
                if (parent_selected) {
                    browser.navigate_up();
                    parent_selected = false;
                } else if (browser.selected_index().has_value()) {
                    if (browser.activate_entry(*browser.selected_index())) {
                        try_load_selected(browser.selected_file());
                    }
                    parent_selected = false;
                }
                scroll_to_selection = true;
            } else if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) {
                if (!browser.filter_query().empty()) {
                    std::string q = browser.filter_query();
                    q.pop_back();
                    browser.set_filter_query(q);
                } else {
                    browser.navigate_up();
                }
                parent_selected = false;
                scroll_to_selection = true;
            }

            // Substring filter typing via ImGuiKey (works even when SDL text input is inactive)
            if (!io.KeyCtrl && !io.KeyAlt && !io.KeySuper) {
                std::string q = browser.filter_query();
                bool added = false;
                for (int k = ImGuiKey_A; k <= ImGuiKey_Z; ++k) {
                    if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(k))) {
                        const char base = io.KeyShift ? 'A' : 'a';
                        q.push_back(static_cast<char>(base + (k - ImGuiKey_A)));
                        added = true;
                    }
                }
                for (int k = ImGuiKey_0; k <= ImGuiKey_9; ++k) {
                    if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(k))) {
                        q.push_back(static_cast<char>('0' + (k - ImGuiKey_0)));
                        added = true;
                    }
                }
                for (int k = ImGuiKey_Keypad0; k <= ImGuiKey_Keypad9; ++k) {
                    if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(k))) {
                        q.push_back(static_cast<char>('0' + (k - ImGuiKey_Keypad0)));
                        added = true;
                    }
                }
                if (ImGui::IsKeyPressed(ImGuiKey_Space)) {
                    q.push_back(' ');
                    added = true;
                }
                if (ImGui::IsKeyPressed(ImGuiKey_Minus)) {
                    q.push_back(io.KeyShift ? '_' : '-');
                    added = true;
                }
                if (ImGui::IsKeyPressed(ImGuiKey_Period) || ImGui::IsKeyPressed(ImGuiKey_KeypadDecimal)) {
                    q.push_back('.');
                    added = true;
                }
                if (ImGui::IsKeyPressed(ImGuiKey_Comma)) {
                    q.push_back(',');
                    added = true;
                }
                if (added) {
                    browser.set_filter_query(q);
                    parent_selected = false;
                    scroll_to_selection = true;
                }
            }
        }

        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.38f);
        if (entries.empty() && !has_parent) {
            ImGui::TextDisabled(browser.filter_query().empty()
                                    ? "(No matching .cue or .toc files in this directory)"
                                    : "(No entries match current filter)");
        } else if (is_icon_view) {
            const ImVec2 grid_origin = ImGui::GetCursorPos();
            ImDrawList* draw_list = ImGui::GetWindowDrawList();
            ImFont* font = ImGui::GetFont();
            const float font_sz = ImGui::GetFontSize();
            const int total_items = (has_parent ? 1 : 0) + static_cast<int>(entries.size());

            for (int item_idx = 0; item_idx < total_items; ++item_idx) {
                const bool is_parent_item = has_parent && (item_idx == 0);
                const std::size_t entry_idx = is_parent_item
                    ? 0
                    : static_cast<std::size_t>(item_idx - (has_parent ? 1 : 0));
                const int col = item_idx % icon_cols;
                const int row = item_idx / icon_cols;

                ImGui::SetCursorPos(ImVec2(
                    grid_origin.x + kGridPad + static_cast<float>(col) * (kCardW + kCardGap),
                    grid_origin.y + kGridPad + static_cast<float>(row) * (kCardH + kCardGap)
                ));
                const ImVec2 card_min = ImGui::GetCursorScreenPos();
                const ImVec2 card_max(card_min.x + kCardW, card_min.y + kCardH);

                const bool is_selected = is_parent_item
                    ? parent_selected
                    : (!parent_selected && browser.selected_index().has_value() && (*browser.selected_index() == entry_idx));

                ImGui::PushID(item_idx);
                ImGui::InvisibleButton("##BrowserIconCard", ImVec2(kCardW, kCardH));
                const bool hovered = ImGui::IsItemHovered();
                const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
                const bool double_clicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                ImGui::PopID();

                if (clicked) {
                    ImGui::SetWindowFocus("##ImageBrowserList");
                    if (is_parent_item) {
                        parent_selected = true;
                    } else {
                        parent_selected = false;
                        browser.select_entry(entry_idx);
                    }
                }
                if (double_clicked) {
                    if (is_parent_item) {
                        browser.navigate_up();
                        parent_selected = false;
                    } else if (browser.activate_entry(entry_idx)) {
                        try_load_selected(browser.selected_file());
                    }
                }
                if (is_selected && scroll_to_selection) {
                    ImGui::SetScrollHereY(0.5f);
                }

                const bool light = IsLightTheme();
                const auto& pal = GetThemePalette();
                const ImU32 card_bg = light
                    ? (is_selected ? IM_COL32(218, 234, 252, 245)
                                   : (hovered ? IM_COL32(236, 241, 248, 245) : IM_COL32(246, 248, 252, 240)))
                    : (is_selected ? IM_COL32(20, 30, 38, 240)
                                   : (hovered ? IM_COL32(24, 28, 34, 230) : IM_COL32(16, 18, 22, 210)));
                draw_list->AddRectFilled(card_min, card_max, card_bg, 6.0f);
                if (is_selected) {
                    DrawDiffusedRectOutline(draw_list, card_min, card_max, 6.0f, pal.accent_bright, 1.5f, true);
                } else {
                    const ImU32 border_col = light
                        ? (hovered ? IM_COL32(85, 145, 220, 210) : IM_COL32(174, 182, 196, 190))
                        : (hovered ? IM_COL32(95, 115, 135, 180) : IM_COL32(46, 50, 58, 150));
                    draw_list->AddRect(card_min, card_max, border_col, 6.0f, 0, 1.0f);
                }

                const bool is_dir = is_parent_item || entries[entry_idx].isDirectory;
                const bool is_img = !is_parent_item && !is_dir &&
                    FileBrowserState::is_supported_image_extension(entries[entry_idx].path);

                DrawBrowserEntryIcon(draw_list,
                                     ImVec2(card_min.x + kCardW * 0.5f, card_min.y + 42.0f),
                                     is_parent_item, is_dir, is_img, is_selected, hovered);

                const std::string& label = is_parent_item ? std::string("..") : entries[entry_idx].name;
                const ImU32 name_col = is_selected
                    ? pal.accent_glow_core
                    : (light
                        ? (is_img ? IM_COL32(12, 86, 196, 255) : IM_COL32(26, 32, 44, 255))
                        : (is_img ? IM_COL32(140, 235, 255, 255) : IM_COL32(224, 230, 240, 255)));
                DrawCenteredText(draw_list, font, font_sz,
                                 card_min.x + 8.0f, kCardW - 16.0f, card_min.y + 78.0f,
                                 name_col, label);

                const std::string sub = is_parent_item
                    ? "Parent Dir"
                    : (is_dir ? "Folder" : FormatFileSize(entries[entry_idx].fileSize));
                DrawCenteredText(draw_list, font, font_sz * 0.78f,
                                 card_min.x + 8.0f, kCardW - 16.0f, card_min.y + 101.0f,
                                 light ? IM_COL32(86, 96, 112, 230) : IM_COL32(140, 150, 165, 215), sub);

                if (hovered) {
                    ImGui::SetTooltip("%s", label.c_str());
                }
            }
        } else if (ImGui::BeginTable("##FileBrowserTable", 3,
                                     ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY)) {
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 76.0f);
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 114.0f);
            ImGui::TableHeadersRow();

            if (has_parent) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(
                    IsLightTheme() ? ImVec4(0.08f, 0.42f, 0.82f, 1.0f) : ImVec4(0.45f, 0.85f, 1.0f, 1.0f),
                    "[DIR]");

                ImGui::TableSetColumnIndex(1);
                if (ImGui::Selectable("..", parent_selected,
                                      ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                    parent_selected = true;
                    ImGui::SetWindowFocus("##ImageBrowserList");
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        browser.navigate_up();
                        parent_selected = false;
                    }
                }
                if (parent_selected && scroll_to_selection) {
                    ImGui::SetScrollHereY(0.5f);
                }

                ImGui::TableSetColumnIndex(2);
                ImGui::TextDisabled("--");
            }

            for (std::size_t i = 0; i < entries.size(); ++i) {
                const auto& entry = entries[i];
                const bool is_selected = !parent_selected &&
                    browser.selected_index().has_value() && (*browser.selected_index() == i);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                if (entry.isDirectory) {
                    ImGui::TextColored(
                        IsLightTheme() ? ImVec4(0.68f, 0.44f, 0.04f, 1.0f) : ImVec4(0.95f, 0.78f, 0.30f, 1.0f),
                        "[DIR]");
                } else if (FileBrowserState::is_supported_image_extension(entry.path)) {
                    ImGui::TextColored(EjectAccentColor(), "[IMG]");
                } else {
                    ImGui::TextDisabled("[FILE]");
                }

                ImGui::TableSetColumnIndex(1);
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Selectable(entry.name.c_str(), is_selected,
                                      ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                    parent_selected = false;
                    browser.select_entry(i);
                    ImGui::SetWindowFocus("##ImageBrowserList");
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        if (browser.activate_entry(i)) {
                            try_load_selected(browser.selected_file());
                        }
                    }
                }
                if (is_selected && scroll_to_selection) {
                    ImGui::SetScrollHereY(0.5f);
                }
                ImGui::PopID();

                ImGui::TableSetColumnIndex(2);
                if (entry.isDirectory) {
                    ImGui::TextDisabled("--");
                } else {
                    const std::string sz_str = FormatFileSize(entry.fileSize);
                    ImGui::TextUnformatted(sz_str.c_str());
                }
            }
            ImGui::EndTable();
        }
        ImGui::PopFont();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::Spacing();
    if (!browser.error_message().empty()) {
        ImGui::TextColored(ImVec4(1.0f, 0.38f, 0.35f, 1.0f), "%s", browser.error_message().c_str());
    } else if (!browser.selected_file().empty()) {
        ImGui::TextColored(EjectAccentColor(), "Selected: %s",
                           browser.selected_file().filename().string().c_str());
    } else {
        ImGui::TextDisabled("Arrows/PgUp/PgDn to navigate, Enter to open/load, Backspace/Alt+Up for parent, type to filter.");
    }
}

std::string ToLowerAscii(const std::string& text) {
    std::string out = text;
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

void DrawHighlightedText(ImDrawList* draw_list,
                         ImVec2& pos,
                         const std::string& text,
                         const std::string& query_lower,
                         ImU32 normal_col,
                         ImU32 highlight_col) {
    if (text.empty()) {
        return;
    }

    auto draw_span = [&](std::size_t start, std::size_t len, ImU32 col) {
        if (len == 0) {
            return;
        }
        const char* begin = text.data() + start;
        const char* end = begin + len;
        draw_list->AddText(pos, col, begin, end);
        pos.x += ImGui::CalcTextSize(begin, end).x;
    };

    if (query_lower.empty()) {
        draw_span(0, text.size(), normal_col);
        return;
    }

    const std::string text_lower = ToLowerAscii(text);
    std::size_t cursor = 0;
    while (cursor < text.size()) {
        const std::size_t match_pos = text_lower.find(query_lower, cursor);
        if (match_pos == std::string::npos) {
            draw_span(cursor, text.size() - cursor, normal_col);
            break;
        }
        draw_span(cursor, match_pos - cursor, normal_col);
        draw_span(match_pos, query_lower.size(), highlight_col);
        cursor = match_pos + query_lower.size();
    }
}

void RenderLibraryScreen(CdDisplayModel& model, bool just_entered) {
    static LibraryCatalogState library;
    static char search_buf[128] = "";

    auto load_library_entry = [&](const LibraryEntry& entry) {
        model.load_disc(entry.artist, entry.album, entry.tracks);
        model.set_has_cddb_data(true);
    };

    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    ImGui::BeginChild("##LibRoot", ImVec2(0.0f, 0.0f), false,
                      ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoBackground);

    // Search + Filter + Sort + View Toggle toolbar
    AppSettings settings = model.app_settings();
    const bool is_cover_view = (settings.library_view == LibraryViewMode::Covers);
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float item_gap_x = ImGui::GetStyle().ItemSpacing.x;
    constexpr float kViewBtnW = 34.0f;
    const float view_btn_h = ImGui::GetFrameHeight();
    const bool wrap_toolbar = (avail_w < 600.0f);
    const float genre_w = wrap_toolbar
        ? std::max(110.0f, (avail_w - kViewBtnW - 2.0f * item_gap_x) * 0.45f)
        : 150.0f;
    const float sort_w = wrap_toolbar
        ? std::max(120.0f, avail_w - genre_w - kViewBtnW - 2.0f * item_gap_x)
        : 175.0f;
    const float search_w = wrap_toolbar
        ? avail_w
        : std::max(160.0f, avail_w - genre_w - sort_w - kViewBtnW - 3.0f * item_gap_x);

    if (just_entered) {
        ImGui::SetWindowFocus();
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(search_w);
    {
        ScopedSearchBarStyle search_style;
        if (ImGui::InputTextWithHint("##LibSearch", "Search artist, album, or track...",
                                     search_buf, sizeof(search_buf))) {
            library.set_search_query(search_buf);
        }
    }

    if (!wrap_toolbar) {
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
                                 lib_view_tip, is_cover_view)) {
        settings.library_view = is_cover_view ? LibraryViewMode::List : LibraryViewMode::Covers;
        model.set_app_settings(settings);
        save_app_settings(default_settings_path(), settings);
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

    const std::string query_lower = ToLowerAscii(library.search_query());
    const ImU32 kMatchGreenCol = IsLightTheme()
        ? IM_COL32(12, 145, 62, 255)
        : IM_COL32(64, 230, 115, 255);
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
    ImGui::PushStyleColor(ImGuiCol_ChildBg, EjectChildBgColor());
    ImGui::BeginChild("##LibAlbumList", ImVec2(albums_w, albums_h), true,
                      ImGuiWindowFlags_NoNavInputs);
    {
        if (matches.empty()) {
            ImGui::TextDisabled("No albums match your search/filter criteria.");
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
            const bool light_theme = IsLightTheme();
            const ImU32 title_col = light_theme ? IM_COL32(12, 78, 195, 255) : IM_COL32(0, 230, 255, 255);
            const ImU32 artist_col = light_theme ? IM_COL32(28, 34, 46, 255) : IM_COL32(215, 222, 232, 255);
            const ImU32 meta_col = light_theme ? IM_COL32(82, 92, 108, 255) : IM_COL32(150, 160, 175, 255);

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

                // True 1:1 square CD case (cover art placeholder when no cover image is available)
                const auto& pal = GetThemePalette();
                const float case_x = card_min.x + (card_w - case_size) * 0.5f;
                const ImVec2 case_min(case_x, card_min.y);
                const ImVec2 case_max(case_x + case_size, card_min.y + case_size);
                const ImU32 case_bg = light_theme
                    ? (is_selected ? IM_COL32(226, 238, 252, 255)
                                   : (hovered ? IM_COL32(236, 242, 250, 255) : IM_COL32(244, 246, 250, 255)))
                    : (is_selected ? IM_COL32(18, 28, 36, 255)
                                   : (hovered ? IM_COL32(20, 24, 30, 255) : IM_COL32(12, 15, 20, 255)));
                dl->AddRectFilled(case_min, case_max, case_bg, 4.0f);

                // Jewel case spine on the left
                const float spine_w = std::max(10.0f, case_size * 0.075f);
                dl->AddRectFilled(case_min, ImVec2(case_min.x + spine_w, case_max.y),
                                  light_theme ? IM_COL32(218, 224, 234, 255) : IM_COL32(24, 29, 36, 255), 3.0f);
                dl->AddLine(ImVec2(case_min.x + spine_w, case_min.y + 1.0f),
                            ImVec2(case_min.x + spine_w, case_max.y - 1.0f),
                            light_theme ? IM_COL32(168, 178, 194, 200) : IM_COL32(70, 82, 96, 150), 1.0f);

                // CD disc inside the case
                const ImVec2 disc_center(
                    case_min.x + spine_w + (case_size - spine_w) * 0.5f,
                    case_min.y + case_size * 0.5f
                );
                const float disc_r = (case_size - spine_w) * 0.38f;
                dl->AddCircleFilled(disc_center, disc_r,
                                    light_theme ? IM_COL32(224, 233, 245, 255) : IM_COL32(22, 34, 44, 240), 48);
                dl->AddCircle(disc_center, disc_r,
                              light_theme ? IM_COL32(55, 130, 215, 200) : IM_COL32(0, 210, 240, 160), 48, 1.6f);
                dl->AddCircle(disc_center, disc_r * 0.66f,
                              light_theme ? IM_COL32(110, 160, 215, 125) : IM_COL32(0, 160, 195, 85), 36, 1.0f);
                dl->AddCircle(disc_center, disc_r * 0.28f,
                              light_theme ? IM_COL32(70, 140, 215, 175) : IM_COL32(0, 210, 240, 130), 28, 1.2f);
                dl->AddCircleFilled(disc_center, disc_r * 0.13f, case_bg);

                // Selection / hover outline directly on the square CD case
                if (is_selected) {
                    DrawDiffusedRectOutline(dl, case_min, case_max, 4.0f, pal.accent_bright, 1.5f, true);
                } else {
                    const ImU32 border_col = light_theme
                        ? (hovered ? IM_COL32(85, 145, 220, 220) : IM_COL32(162, 172, 188, 200))
                        : (hovered ? IM_COL32(105, 130, 155, 200) : IM_COL32(65, 78, 95, 160));
                    dl->AddRect(case_min, case_max, border_col, 4.0f, 0, 1.2f);
                }

                // Disc info underneath the square case: album, group/artist, year & genre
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

        // Selected album track preview (side-by-side when wide, underneath when narrow)
        ImGui::BeginChild("##LibTrackPreview", ImVec2(tracks_w, tracks_h), true);
        {
            if (!selected_entry) {
                ImGui::TextDisabled("Select an album to preview tracks.");
            } else {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const bool light_theme = IsLightTheme();
                const ImU32 title_col = light_theme ? IM_COL32(12, 78, 195, 255) : IM_COL32(0, 230, 255, 255);
                const ImU32 sub_col = light_theme ? IM_COL32(34, 42, 56, 255) : IM_COL32(204, 214, 230, 255);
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
                                 false, selected_entry != nullptr)) {
        load_library_entry(*selected_entry);
    }
    ImGui::SetCursorScreenPos(ImVec2(load_pos.x, load_pos.y + 42.0f));
    ImGui::Dummy(ImVec2(1.0f, 1.0f));
    ImGui::EndChild();
    ImGui::PopFont();
}

void RenderDiskInfoScreen(CdDisplayModel& model) {
    static DiskInfoState info_state;
    static int narrow_tab = 0; // 0 = Cover, 1 = Album Info, 2 = Tracks Info

    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float avail_h = ImGui::GetContentRegionAvail().y;
    constexpr float kMinSplitWidth = 720.0f;
    const bool use_vertical_tabs = (avail_w < kMinSplitWidth);

    auto render_album_header = [&]() {
        ImGui::TextColored(EjectAccentColor(), "%s", model.album_title().c_str());
        const auto release_year = info_state.release_year_for_album(model.artist_name(), model.album_title());
        if (release_year.has_value()) {
            ImGui::Text("Artist: %s  |  Released: %d", model.artist_name().c_str(), *release_year);
        } else {
            ImGui::Text("Artist: %s  |  Released: Unknown", model.artist_name().c_str());
        }
        ImGui::Spacing();
    };

    auto render_cover_viewer = [&](float region_w, float region_h) {
        const auto& slots = info_state.inlay_slots();
        const std::size_t inlay_idx = info_state.active_inlay_index();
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
        const bool light = IsLightTheme();
        const auto& pal = GetThemePalette();
        const ImU32 cover_bg = light ? IM_COL32(244, 246, 250, 255) : IM_COL32(16, 18, 22, 255);
        const ImU32 cover_border = light ? IM_COL32(150, 162, 180, 220) : IM_COL32(0, 180, 220, 140);

        draw_list->AddRectFilled(art_min, art_max, cover_bg, 4.0f);
        draw_list->AddRect(art_min, art_max, cover_border, 4.0f, 0, 1.5f);

        // Stylized CD jewel-case disc graphic scaled to the square cover frame
        const float disc_radius = std::max(36.0f, art_size * 0.34f);
        const ImVec2 disc_center(art_min.x + art_size * 0.5f, art_min.y + art_size * 0.5f);
        if (light) {
            draw_list->AddCircleFilled(disc_center, disc_radius, IM_COL32(224, 233, 245, 255), 48);
        }
        draw_list->AddCircle(disc_center, disc_radius,
                             light ? IM_COL32(55, 130, 215, 200) : IM_COL32(0, 210, 240, 140), 48, 1.8f);
        draw_list->AddCircle(disc_center, disc_radius * 0.68f,
                             light ? IM_COL32(110, 160, 215, 125) : IM_COL32(0, 160, 195, 70), 40, 1.0f);
        draw_list->AddCircle(disc_center, disc_radius * 0.30f,
                             light ? IM_COL32(70, 140, 215, 175) : IM_COL32(0, 210, 240, 120), 28, 1.3f);
        draw_list->AddCircleFilled(disc_center, disc_radius * 0.14f, cover_bg);

        char slot_badge[64];
        std::snprintf(slot_badge, sizeof(slot_badge), "%zu / %zu: %s",
                      inlay_idx + 1, slots.size(), active_slot.label.c_str());
        draw_list->PushClipRect(art_min, art_max, true);
        draw_list->AddText(ImVec2(art_min.x + 12.0f, art_min.y + 10.0f), pal.accent_glow_core, slot_badge);
        draw_list->AddText(ImVec2(art_min.x + 12.0f, art_max.y - 28.0f),
                           light ? IM_COL32(78, 88, 104, 235) : IM_COL32(170, 180, 195, 220),
                           active_slot.subtitle.c_str());
        draw_list->PopClipRect();

        ImGui::Dummy(ImVec2(region_w, art_size + 8.0f));

        // Prev / Next icon buttons centered underneath the square cover
        const float total_nav_w = 2.0f * kBtnW + kBtnGap;
        const ImVec2 nav_row_pos = ImGui::GetCursorScreenPos();
        const float nav_start_x = cursor_start.x + (region_w - total_nav_w) * 0.5f;
        if (RenderHardwareIconButton("##InlayPrev", ImVec2(nav_start_x, nav_row_pos.y),
                                     ImVec2(kBtnW, kBtnH), NavButtonIcon::Prev, "Previous inlay")) {
            info_state.prev_inlay();
        }
        if (RenderHardwareIconButton("##InlayNext", ImVec2(nav_start_x + kBtnW + kBtnGap, nav_row_pos.y),
                                     ImVec2(kBtnW, kBtnH), NavButtonIcon::Next, "Next inlay")) {
            info_state.next_inlay();
        }
        ImGui::SetCursorScreenPos(ImVec2(cursor_start.x, nav_row_pos.y + kBtnH + 4.0f));
        ImGui::Dummy(ImVec2(1.0f, 1.0f));
    };

    auto render_album_info = [&]() {
        const auto sources = info_state.editorial_sources_for_album(
            model.artist_name(), model.album_title());
        for (std::size_t i = 0; i < sources.size(); ++i) {
            if (i > 0) {
                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();
            }
            ImGui::TextColored(EjectAccentColor(), "%s",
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
        ImGui::TextColored(EjectAccentColor(),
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
                                     tab_pos, ImVec2(tab_w, 36.0f), narrow_tab == 0)) {
            narrow_tab = 0;
        }
        if (RenderHardwareTextButton("##InfoTabAlbum", "Album Info",
                                     ImVec2(tab_pos.x + tab_w + kTabGap, tab_pos.y),
                                     ImVec2(tab_w, 36.0f), narrow_tab == 1)) {
            narrow_tab = 1;
        }
        if (RenderHardwareTextButton("##InfoTabTracks", "Tracks Info",
                                     ImVec2(tab_pos.x + 2.0f * (tab_w + kTabGap), tab_pos.y),
                                     ImVec2(tab_w, 36.0f), narrow_tab == 2)) {
            narrow_tab = 2;
        }
        ImGui::SetCursorScreenPos(ImVec2(tab_pos.x, tab_pos.y + 46.0f));

        if (narrow_tab == 0) {
            const float rem_h = std::max(190.0f, ImGui::GetContentRegionAvail().y);
            ImGui::BeginChild("##DiskInfoCoverTab", ImVec2(0.0f, rem_h), false,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            render_cover_viewer(avail_w, rem_h);
            ImGui::EndChild();
        } else {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, EjectChildBgColor());
            ImGui::BeginChild("##DiskInfoTabContent", ImVec2(0.0f, 0.0f), true);
            if (narrow_tab == 1) {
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

        // Left column: Square Multi-Inlay Cover Art Viewer + Album/Release Summary
        ImGui::BeginChild("##DiskInfoLeft", ImVec2(left_col_w, avail_h), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        {
            render_album_header();
            render_cover_viewer(left_col_w, ImGui::GetContentRegionAvail().y);
        }
        ImGui::EndChild();

        ImGui::SameLine(0.0f, 16.0f);

        // Right column: Two tabs ("Album info" and "Tracks info")
        ImGui::BeginChild("##DiskInfoRight", ImVec2(0.0f, avail_h), false);
        {
            const ImVec2 tab_pos = ImGui::GetCursorScreenPos();
            const std::size_t active_tab = info_state.active_source_index() % 2;

            if (RenderHardwareTextButton("##InfoTabAlbum", "Album Info",
                                         tab_pos, ImVec2(160.0f, 36.0f), active_tab == 0)) {
                info_state.set_active_source_index(0);
            }
            if (RenderHardwareTextButton("##InfoTabTracks", "Tracks Info",
                                         ImVec2(tab_pos.x + 170.0f, tab_pos.y), ImVec2(160.0f, 36.0f), active_tab == 1)) {
                info_state.set_active_source_index(1);
            }
            ImGui::SetCursorScreenPos(ImVec2(tab_pos.x, tab_pos.y + 46.0f));

            ImGui::PushStyleColor(ImGuiCol_ChildBg, EjectChildBgColor());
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

void DrawBoldSettingLabel(const char* label) {
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
    draw_list->AddText(pos, col, label);
    draw_list->AddText(ImVec2(pos.x + 0.8f, pos.y), col, label);
    const ImVec2 sz = ImGui::CalcTextSize(label);
    ImGui::Dummy(ImVec2(sz.x + 1.0f, sz.y));
}

void RenderPlaybackSettingsTab(AppSettings& settings, bool& changed) {
    ImGui::Spacing();
    DrawBoldSettingLabel("Startup & Disc Loading:");
    ImGui::Spacing();

    if (ImGui::Checkbox("Play when started", &settings.play_when_started)) {
        changed = true;
    }
    ImGui::TextDisabled("Automatically begin playback when the application starts.");
    ImGui::Spacing();

    if (ImGui::Checkbox("Auto play on disc load", &settings.auto_play_on_disc_load)) {
        changed = true;
    }
    ImGui::TextDisabled("Automatically start playing after loading a CD, image file, or library album.");
    ImGui::Spacing();
}

void RenderInterfaceSettingsTab(AppSettings& settings, bool& changed) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float combo_w = std::min(280.0f, std::max(180.0f, avail_w));

    ImGui::Spacing();
    DrawBoldSettingLabel("Theme:");
    const char* theme_items[] = {"Dark (Brushed Charcoal)", "Light (Stainless Steel)"};
    int theme_idx = (settings.theme == AppTheme::Light) ? 1 : 0;
    ImGui::SetNextItemWidth(combo_w);
    if (ImGui::Combo("##Theme", &theme_idx, theme_items, 2)) {
        settings.theme = (theme_idx == 1) ? AppTheme::Light : AppTheme::Dark;
        changed = true;
    }
    ImGui::TextDisabled("Dark brushed metal with amber indicators, or stainless steel with blue indicators.");
    ImGui::Spacing();

    DrawBoldSettingLabel("Font:");
    const float font_name_w = std::min(220.0f, std::max(140.0f, avail_w * 0.55f));
    const float font_size_w = std::min(180.0f, std::max(120.0f, avail_w - font_name_w - ImGui::GetStyle().ItemSpacing.x));
    const char* font_items[] = {
        "Default (ProggyVector)",
        "Roboto Medium",
        "Droid Sans",
        "Cousine (Monospace)",
        "Karla",
        "Pixel Operator"
    };
    int font_idx = static_cast<int>(settings.font);
    if (font_idx < 0 || font_idx >= 6) {
        font_idx = 0;
    }
    ImGui::SetNextItemWidth(font_name_w);
    if (ImGui::Combo("##Font", &font_idx, font_items, 6)) {
        settings.font = static_cast<AppFont>(font_idx);
        changed = true;
    }
    ImGui::SameLine();
    const char* font_size_items[] = {
        "Small (85%)",
        "Normal (100%)",
        "Medium (115%)",
        "Large (130%)",
        "Extra Large (150%)"
    };
    int font_size_idx = static_cast<int>(settings.font_size);
    if (font_size_idx < 0 || font_size_idx >= 5) {
        font_size_idx = 1;
    }
    ImGui::SetNextItemWidth(font_size_w);
    if (ImGui::Combo("##FontSize", &font_size_idx, font_size_items, 5)) {
        settings.font_size = static_cast<AppFontSize>(font_size_idx);
        changed = true;
    }
    ImGui::TextDisabled("Interface typeface and global font scale (all options include UTF-8 / Cyrillic fallback).");
    ImGui::Spacing();

    DrawBoldSettingLabel("Layout:");
    const char* layout_items[] = {"Dynamic (Auto)", "Horizontal", "Vertical"};
    int layout_idx = 0;
    switch (settings.layout_mode) {
        case LayoutMode::Dynamic:
            layout_idx = 0;
            break;
        case LayoutMode::Horizontal:
            layout_idx = 1;
            break;
        case LayoutMode::Vertical:
            layout_idx = 2;
            break;
    }
    ImGui::SetNextItemWidth(combo_w);
    if (ImGui::Combo("##Layout", &layout_idx, layout_items, 3)) {
        if (layout_idx == 0) {
            settings.layout_mode = LayoutMode::Dynamic;
        } else if (layout_idx == 1) {
            settings.layout_mode = LayoutMode::Horizontal;
        } else {
            settings.layout_mode = LayoutMode::Vertical;
        }
        changed = true;
    }
    ImGui::TextDisabled("Dynamic adapts between horizontal, vertical, and minimal based on window size.");
    ImGui::Spacing();

    DrawBoldSettingLabel("Player Panels & Window:");
    if (ImGui::Checkbox("Show playlist", &settings.show_playlist)) {
        changed = true;
    }
    ImGui::TextDisabled("Display the track playlist when enough room is available.");
    ImGui::Spacing();

    if (ImGui::Checkbox("Show CD cover", &settings.show_cd_cover)) {
        changed = true;
    }
    ImGui::TextDisabled("Display the square CD cover under controls in horizontal layout when room allows.");
    ImGui::Spacing();

    if (ImGui::Checkbox("Borderless window", &settings.borderless_window)) {
        changed = true;
    }
    ImGui::TextDisabled("Hide title bar and borders; drag to move, double-click to maximize, drag bottom-right corner to resize.");
    ImGui::Spacing();

    DrawBoldSettingLabel("Image/File browser view:");
    const char* browser_view_items[] = {"List", "Icons"};
    int browser_view_idx = (settings.file_browser_view == FileBrowserViewMode::Icons) ? 1 : 0;
    ImGui::SetNextItemWidth(combo_w);
    if (ImGui::Combo("##BrowserView", &browser_view_idx, browser_view_items, 2)) {
        settings.file_browser_view = (browser_view_idx == 1)
            ? FileBrowserViewMode::Icons
            : FileBrowserViewMode::List;
        changed = true;
    }
    ImGui::TextDisabled("Default display mode (List or Icons) for the Image/File browser.");
    ImGui::Spacing();

    DrawBoldSettingLabel("Library view:");
    const char* library_view_items[] = {"List", "Covers"};
    int library_view_idx = (settings.library_view == LibraryViewMode::Covers) ? 1 : 0;
    ImGui::SetNextItemWidth(combo_w);
    if (ImGui::Combo("##LibraryView", &library_view_idx, library_view_items, 2)) {
        settings.library_view = (library_view_idx == 1)
            ? LibraryViewMode::Covers
            : LibraryViewMode::List;
        changed = true;
    }
    ImGui::TextDisabled("Default display mode (List or Covers) for the CD Library.");
    ImGui::Spacing();
}

void RenderSettingsScreen(CdDisplayModel& model) {
    static std::string status_msg;
    static int active_tab = 0;

    struct SettingsTab {
        const char* label;
        void (*render)(AppSettings&, bool&);
    };
    constexpr SettingsTab kTabs[] = {
        {"Playback", RenderPlaybackSettingsTab},
        {"Interface", RenderInterfaceSettingsTab},
    };
    constexpr int kNumTabs = static_cast<int>(sizeof(kTabs) / sizeof(kTabs[0]));

    int requested_tab = -1;
    const ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && !io.KeyAlt && !io.KeySuper) {
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false)) {
            requested_tab = (active_tab + kNumTabs - 1) % kNumTabs;
        } else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false)) {
            requested_tab = (active_tab + 1) % kNumTabs;
        }
    }

    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    ImGui::BeginChild("##SettingsScroll", ImVec2(0.0f, 0.0f), false, ImGuiWindowFlags_NoBackground);
    {
        AppSettings settings = model.app_settings();
        bool changed = false;

        if (IsLightTheme()) {
            ImGui::PushStyleColor(ImGuiCol_Tab, ImVec4(0.78f, 0.82f, 0.88f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_TabHovered, ImVec4(0.64f, 0.76f, 0.92f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_TabSelected, ImVec4(0.56f, 0.72f, 0.92f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_TabDimmed, ImVec4(0.82f, 0.85f, 0.90f, 0.90f));
            ImGui::PushStyleColor(ImGuiCol_TabDimmedSelected, ImVec4(0.66f, 0.78f, 0.92f, 0.95f));
        } else {
            ImGui::PushStyleColor(ImGuiCol_Tab, ImVec4(0.11f, 0.13f, 0.17f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_TabHovered, ImVec4(0.16f, 0.30f, 0.38f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_TabSelected, ImVec4(0.12f, 0.42f, 0.52f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_TabDimmed, ImVec4(0.09f, 0.11f, 0.14f, 0.90f));
            ImGui::PushStyleColor(ImGuiCol_TabDimmedSelected, ImVec4(0.12f, 0.32f, 0.40f, 0.95f));
        }

        if (ImGui::BeginTabBar("##SettingsTabs", ImGuiTabBarFlags_None)) {
            for (int i = 0; i < kNumTabs; ++i) {
                const ImGuiTabItemFlags flags =
                    (requested_tab == i) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
                if (ImGui::BeginTabItem(kTabs[i].label, nullptr, flags)) {
                    active_tab = i;
                    kTabs[i].render(settings, changed);
                    ImGui::EndTabItem();
                }
            }
            ImGui::EndTabBar();
        }

        ImGui::PopStyleColor(5);

        if (changed) {
            model.set_app_settings(settings);
            const auto cfg_path = default_settings_path();
            if (save_app_settings(cfg_path, settings)) {
                status_msg = "Settings saved to " + cfg_path.string();
            } else {
                status_msg = "Settings updated in memory (could not write " + cfg_path.string() + ").";
            }
        }

        if (!status_msg.empty()) {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.25f, 0.90f, 0.45f, 1.0f), "%s", status_msg.c_str());
        }
    }
    ImGui::EndChild();
    ImGui::PopFont();
}

void RenderAboutScreen() {
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, EjectChildBgColor());
    ImGui::BeginChild("##AboutContent", ImVec2(0.0f, 0.0f), true);
    {
        ImGui::TextColored(EjectAccentColor(), "MyCDs");
        ImGui::SameLine();
        ImGui::TextDisabled("v0.1.0");
        ImGui::Spacing();

        ImGui::TextWrapped(
            "A compact disc player and library browser featuring physical CD drive playback, "
            ".cue/.toc disc image support, CDDB metadata lookup, and a tactile brushed-metal hi-fi UI."
        );
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::TextColored(EjectSectionHeaderColor(), "Author:");
        ImGui::SameLine();
        ImGui::TextUnformatted("Kirill Gorelov");

        ImGui::TextColored(EjectSectionHeaderColor(), "Version:");
        ImGui::SameLine();
        ImGui::TextUnformatted("0.1.0");

        ImGui::TextColored(EjectSectionHeaderColor(), "GitHub:");
        ImGui::SameLine();
        ImGui::TextLinkOpenURL("https://github.com/kgorelov/mycds");

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::TextColored(EjectAccentColor(), "Eject Menu Shortcuts");
        ImGui::Spacing();
        ImGui::TextDisabled("  Ctrl+Up / Ctrl+Down   Previous / Next screen");
        ImGui::TextDisabled("  Ctrl+C                CD");
        ImGui::TextDisabled("  Ctrl+F                Image/File");
        ImGui::TextDisabled("  Ctrl+L                Library");
        ImGui::TextDisabled("  Ctrl+D                Disc Info");
        ImGui::TextDisabled("  Ctrl+S                Settings");
        ImGui::TextDisabled("  Ctrl+A                About");
        ImGui::TextDisabled("  ESC                   Return to CD Player");
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

} // namespace

void RenderEjectMenu(CdDisplayModel& model, const ImVec2& size) {
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float total_w = (size.x > 0.0f) ? size.x : std::max(avail.x, 600.0f);
    const float total_h = (size.y > 0.0f) ? size.y : std::max(avail.y, 380.0f);

    const ImVec2 origin = ImGui::GetCursorScreenPos();

    constexpr float kExpandedSidebarWidth = 210.0f;
    constexpr float kCompactSidebarWidth = 72.0f;
    const bool compact_sidebar = (kExpandedSidebarWidth > total_w * 0.25f);
    const float sidebar_width = compact_sidebar ? kCompactSidebarWidth : kExpandedSidebarWidth;
    const float panel_gap = compact_sidebar ? 12.0f : 18.0f;
    const float inner_pad_x = compact_sidebar ? 12.0f : 16.0f;
    constexpr float kInnerPadY = 20.0f;
    constexpr float kBtnHeight = 42.0f;
    constexpr float kBtnGap = 10.0f;

    // -------------------------------------------------------------------------
    // Left Navigation Panel
    // -------------------------------------------------------------------------
    const ImVec2 sidebar_min = origin;
    const ImVec2 sidebar_max(origin.x + sidebar_width, origin.y + total_h);
    GetBrushedMetal().RenderPanelChassis(draw_list, sidebar_min, sidebar_max, 8.0f);
    DrawCornerScrews(draw_list, sidebar_min, sidebar_max);

    // Subtle silkscreen header label
    const char* menu_header = compact_sidebar ? "MENU" : "EJECT MENU";
    const ImVec2 header_sz = ImGui::CalcTextSize(menu_header);
    draw_list->AddText(
        ImVec2(sidebar_min.x + (sidebar_width - header_sz.x) * 0.5f, sidebar_min.y + 12.0f),
        IsLightTheme() ? IM_COL32(62, 72, 88, 225) : IM_COL32(140, 150, 165, 200),
        menu_header
    );

    const float btn_width = sidebar_width - 2.0f * inner_pad_x;
    float btn_y = sidebar_min.y + 38.0f;

    auto nav_icon_for_screen = [](EjectMenuScreen screen) {
        switch (screen) {
            case EjectMenuScreen::Cd:
                return NavButtonIcon::CdDisc;
            case EjectMenuScreen::ImageFile:
                return NavButtonIcon::Folder;
            case EjectMenuScreen::Library:
                return NavButtonIcon::Library;
            case EjectMenuScreen::DiskInfo:
                return NavButtonIcon::DiscInfo;
            case EjectMenuScreen::Settings:
                return NavButtonIcon::Settings;
            case EjectMenuScreen::About:
                return NavButtonIcon::About;
        }
        return NavButtonIcon::CdDisc;
    };

    auto switch_screen = [&](EjectMenuScreen target) {
        if (model.active_eject_screen() != target) {
            model.set_active_eject_screen(target);
            GetPersistentUiState().last_eject_screen = target;
            SavePersistentUiState();
        }
    };

    const ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && !io.KeyAlt && !io.KeySuper) {
        constexpr std::size_t kNumScreens = sizeof(kNavItems) / sizeof(kNavItems[0]);
        auto current_screen_index = [&]() -> std::size_t {
            for (std::size_t i = 0; i < kNumScreens; ++i) {
                if (kNavItems[i].screen == model.active_eject_screen()) {
                    return i;
                }
            }
            return 0;
        };

        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, false)) {
            const std::size_t idx = current_screen_index();
            switch_screen(kNavItems[(idx + kNumScreens - 1) % kNumScreens].screen);
        } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, false)) {
            const std::size_t idx = current_screen_index();
            switch_screen(kNavItems[(idx + 1) % kNumScreens].screen);
        } else if (ImGui::IsKeyPressed(ImGuiKey_C, false)) {
            switch_screen(EjectMenuScreen::Cd);
        } else if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            switch_screen(EjectMenuScreen::ImageFile);
        } else if (ImGui::IsKeyPressed(ImGuiKey_L, false)) {
            switch_screen(EjectMenuScreen::Library);
        } else if (ImGui::IsKeyPressed(ImGuiKey_D, false)) {
            switch_screen(EjectMenuScreen::DiskInfo);
        } else if (ImGui::IsKeyPressed(ImGuiKey_S, false)) {
            switch_screen(EjectMenuScreen::Settings);
        } else if (ImGui::IsKeyPressed(ImGuiKey_A, false)) {
            switch_screen(EjectMenuScreen::About);
        }
    }

    for (const auto& item : kNavItems) {
        const bool is_active = (model.active_eject_screen() == item.screen);
        const bool clicked = RenderHardwareNavButton(
            item.id,
            ImVec2(sidebar_min.x + inner_pad_x, btn_y),
            ImVec2(btn_width, kBtnHeight),
            nav_icon_for_screen(item.screen),
            compact_sidebar ? nullptr : item.label,
            compact_sidebar ? item.label : nullptr,
            is_active);
        if (clicked) {
            switch_screen(item.screen);
        }
        btn_y += kBtnHeight + kBtnGap;
    }

    // Separated Back button anchored at the bottom of the left panel
    const float back_y = sidebar_max.y - kInnerPadY - kBtnHeight;
    const float sep_y = back_y - 14.0f;
    draw_list->AddLine(
        ImVec2(sidebar_min.x + inner_pad_x, sep_y),
        ImVec2(sidebar_max.x - inner_pad_x, sep_y),
        IsLightTheme() ? IM_COL32(142, 150, 164, 220) : IM_COL32(28, 30, 35, 255), 1.5f
    );
    draw_list->AddLine(
        ImVec2(sidebar_min.x + inner_pad_x, sep_y + 1.5f),
        ImVec2(sidebar_max.x - inner_pad_x, sep_y + 1.5f),
        IsLightTheme() ? IM_COL32(244, 248, 255, 200) : IM_COL32(75, 80, 90, 140), 1.0f
    );

    const bool back_clicked = RenderHardwareNavButton(
        "##NavBack",
        ImVec2(sidebar_min.x + inner_pad_x, back_y),
        ImVec2(btn_width, kBtnHeight),
        NavButtonIcon::Back,
        compact_sidebar ? nullptr : "Back",
        compact_sidebar ? "Back (ESC)" : "Return to CD Player (ESC)");
    if (back_clicked) {
        model.close_eject_menu();
    }

    // -------------------------------------------------------------------------
    // Right Content Panel
    // -------------------------------------------------------------------------
    const ImVec2 content_min(sidebar_max.x + panel_gap, origin.y);
    const ImVec2 content_max(origin.x + total_w, origin.y + total_h);
    GetBrushedMetal().RenderPanelChassis(draw_list, content_min, content_max, 8.0f);
    DrawCornerScrews(draw_list, content_min, content_max);

    const float content_w = std::max(100.0f, (content_max.x - content_min.x) - 40.0f);
    const float content_h = std::max(100.0f, (content_max.y - content_min.y) - 36.0f);

    ImGui::SetCursorScreenPos(ImVec2(content_min.x + 20.0f, content_min.y + 18.0f));
    ImGui::BeginChild("##EjectMenuContent", ImVec2(content_w, content_h), false,
                      ImGuiWindowFlags_NoBackground);
    {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.45f);
        ImGui::TextColored(EjectAccentColor(), "%s",
                           ScreenTitle(model.active_eject_screen()));
        ImGui::PopFont();
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        static EjectMenuScreen prev_screen = EjectMenuScreen::Cd;
        const bool just_entered_image =
            (model.active_eject_screen() == EjectMenuScreen::ImageFile) &&
            (ImGui::IsWindowAppearing() || prev_screen != EjectMenuScreen::ImageFile);
        const bool just_entered_library =
            (model.active_eject_screen() == EjectMenuScreen::Library) &&
            (ImGui::IsWindowAppearing() || prev_screen != EjectMenuScreen::Library);
        prev_screen = model.active_eject_screen();

        switch (model.active_eject_screen()) {
            case EjectMenuScreen::Cd:
                RenderCdLoadScreen(model);
                break;
            case EjectMenuScreen::ImageFile:
                RenderImageFileScreen(model, just_entered_image);
                break;
            case EjectMenuScreen::Library:
                RenderLibraryScreen(model, just_entered_library);
                break;
            case EjectMenuScreen::DiskInfo:
                RenderDiskInfoScreen(model);
                break;
            case EjectMenuScreen::Settings:
                RenderSettingsScreen(model);
                break;
            case EjectMenuScreen::About:
                RenderAboutScreen();
                break;
        }
    }
    ImGui::EndChild();

    // Advance layout cursor cleanly
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(total_w, total_h));
}

} // namespace mycds::gui
