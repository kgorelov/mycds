#include "gui/cd_eject_menu_widget.h"

#include <algorithm>
#include <cstddef>

#include "gui/cd_brushed_metal.h"
#include "gui/screens/about_screen.h"
#include "gui/screens/cd_load_screen.h"
#include "gui/screens/disk_info_screen.h"
#include "gui/screens/eject_menu_common.h"
#include "gui/screens/image_file_screen.h"
#include "gui/screens/library_screen.h"
#include "gui/screens/settings_screen.h"

namespace mycds::gui {

namespace {

struct NavItem {
    EjectMenuScreen screen;
    const char* id;
    const char* label;
    const char* title;
    NavButtonIcon icon;
    ImGuiKey shortcut_key;
};

constexpr NavItem kNavItems[] = {
    {EjectMenuScreen::Cd,        "##NavCd",        "CD",         "LOAD FROM PHYSICAL CD DRIVE",     NavButtonIcon::CdDisc,   ImGuiKey_C},
    {EjectMenuScreen::ImageFile, "##NavImageFile", "Image/File", "LOAD DISC IMAGE (.CUE / .TOC)",   NavButtonIcon::Folder,   ImGuiKey_F},
    {EjectMenuScreen::Library,   "##NavLibrary",   "Library",    "CD LIBRARY",                      NavButtonIcon::Library,  ImGuiKey_L},
    {EjectMenuScreen::DiskInfo,  "##NavDiskInfo",  "Disc Info",  "DISC INFORMATION & ARTWORK",      NavButtonIcon::DiscInfo, ImGuiKey_D},
    {EjectMenuScreen::Settings,  "##NavSettings",  "Settings",   "PROGRAM SETTINGS",                NavButtonIcon::Settings, ImGuiKey_S},
    {EjectMenuScreen::About,     "##NavAbout",     "About",      "ABOUT MYCDS",                     NavButtonIcon::About,    ImGuiKey_A},
};

const char* ScreenTitle(EjectMenuScreen screen) {
    for (const auto& item : kNavItems) {
        if (item.screen == screen) {
            return item.title;
        }
    }
    return "EJECT MENU";
}

} // namespace

void RenderEjectMenu(GuiSessionState& session, const UiTheme& theme, const ImVec2& size) {
    auto& model = session.model;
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
    GetBrushedMetal().RenderPanelChassis(draw_list, sidebar_min, sidebar_max, theme, 8.0f);
    DrawCornerScrews(draw_list, sidebar_min, sidebar_max, theme);

    const char* menu_header = compact_sidebar ? "MENU" : "EJECT MENU";
    const ImVec2 header_sz = ImGui::CalcTextSize(menu_header);
    draw_list->AddText(
        ImVec2(sidebar_min.x + (sidebar_width - header_sz.x) * 0.5f, sidebar_min.y + 12.0f),
        theme.chassis.silkscreen_label,
        menu_header
    );

    const float btn_width = sidebar_width - 2.0f * inner_pad_x;
    float btn_y = sidebar_min.y + 38.0f;

    auto switch_screen = [&](EjectMenuScreen target) {
        if (model.active_eject_screen() != target) {
            model.set_active_eject_screen(target);
            session.persistent.last_eject_screen = target;
            session.save_persistent_state();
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
        } else {
            for (const auto& item : kNavItems) {
                if (ImGui::IsKeyPressed(item.shortcut_key, false)) {
                    switch_screen(item.screen);
                    break;
                }
            }
        }
    }

    for (const auto& item : kNavItems) {
        const bool is_active = (model.active_eject_screen() == item.screen);
        const bool clicked = RenderHardwareNavButton(
            item.id,
            ImVec2(sidebar_min.x + inner_pad_x, btn_y),
            ImVec2(btn_width, kBtnHeight),
            item.icon,
            compact_sidebar ? nullptr : item.label,
            compact_sidebar ? item.label : nullptr,
            theme,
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
        theme.chassis.divider_shadow, 1.5f
    );
    draw_list->AddLine(
        ImVec2(sidebar_min.x + inner_pad_x, sep_y + 1.5f),
        ImVec2(sidebar_max.x - inner_pad_x, sep_y + 1.5f),
        theme.chassis.divider_highlight, 1.0f
    );

    const bool back_clicked = RenderHardwareNavButton(
        "##NavBack",
        ImVec2(sidebar_min.x + inner_pad_x, back_y),
        ImVec2(btn_width, kBtnHeight),
        NavButtonIcon::Back,
        compact_sidebar ? nullptr : "Back",
        compact_sidebar ? "Back (ESC)" : "Return to CD Player (ESC)",
        theme);
    if (back_clicked) {
        model.close_eject_menu();
    }

    // -------------------------------------------------------------------------
    // Right Content Panel
    // -------------------------------------------------------------------------
    const ImVec2 content_min(sidebar_max.x + panel_gap, origin.y);
    const ImVec2 content_max(origin.x + total_w, origin.y + total_h);
    GetBrushedMetal().RenderPanelChassis(draw_list, content_min, content_max, theme, 8.0f);
    DrawCornerScrews(draw_list, content_min, content_max, theme);

    const float content_w = std::max(100.0f, (content_max.x - content_min.x) - 40.0f);
    const float content_h = std::max(100.0f, (content_max.y - content_min.y) - 36.0f);

    ImGui::SetCursorScreenPos(ImVec2(content_min.x + 20.0f, content_min.y + 18.0f));
    ImGui::BeginChild("##EjectMenuContent", ImVec2(content_w, content_h), false,
                      ImGuiWindowFlags_NoBackground);
    {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.45f);
        ImGui::TextColored(theme.content.text_accent, "%s",
                           ScreenTitle(model.active_eject_screen()));
        ImGui::PopFont();
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const EjectMenuScreen active_screen = model.active_eject_screen();
        const bool just_entered_image =
            (active_screen == EjectMenuScreen::ImageFile) &&
            (ImGui::IsWindowAppearing() || session.previous_eject_screen != EjectMenuScreen::ImageFile);
        const bool just_entered_library =
            (active_screen == EjectMenuScreen::Library) &&
            (ImGui::IsWindowAppearing() || session.previous_eject_screen != EjectMenuScreen::Library);
        session.previous_eject_screen = active_screen;

        switch (active_screen) {
            case EjectMenuScreen::Cd:
                RenderCdLoadScreen(session, theme);
                break;
            case EjectMenuScreen::ImageFile:
                RenderImageFileScreen(session, just_entered_image, theme);
                break;
            case EjectMenuScreen::Library:
                RenderLibraryScreen(session, just_entered_library, theme);
                break;
            case EjectMenuScreen::DiskInfo:
                RenderDiskInfoScreen(session, theme);
                break;
            case EjectMenuScreen::Settings:
                RenderSettingsScreen(session, theme);
                break;
            case EjectMenuScreen::About:
                RenderAboutScreen(theme);
                break;
        }
    }
    ImGui::EndChild();
}

} // namespace mycds::gui
