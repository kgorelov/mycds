#include "cd_cover_widget.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "cd_brushed_metal.h"
#include "cd_ui_style.h"

namespace mycds::gui {

void RenderCdCoverWidget(CdDisplayModel& model, const ImVec2& size) {
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    const ImVec2 cursor_pos = ImGui::GetCursorScreenPos();
    const float panel_w = (size.x > 0.0f) ? size.x : 680.0f;
    const float panel_h = (size.y > 0.0f) ? size.y : 180.0f;

    const ImVec2 panel_min = cursor_pos;
    const ImVec2 panel_max(cursor_pos.x + panel_w, cursor_pos.y + panel_h);

    GetBrushedMetal().RenderPanelChassis(draw_list, panel_min, panel_max, 8.0f);
    DrawChassisScrew(draw_list, ImVec2(panel_min.x + 10.0f, panel_min.y + 10.0f));
    DrawChassisScrew(draw_list, ImVec2(panel_max.x - 10.0f, panel_min.y + 10.0f));
    DrawChassisScrew(draw_list, ImVec2(panel_min.x + 10.0f, panel_max.y - 10.0f));
    DrawChassisScrew(draw_list, ImVec2(panel_max.x - 10.0f, panel_max.y - 10.0f));

    // Reserve a compact 2-line footer at the bottom for album info + Disc Info shortcut
    constexpr float kPadX = 20.0f;
    constexpr float kPadTop = 16.0f;
    constexpr float kPadBottom = 14.0f;
    constexpr float kFooterH = 40.0f;
    constexpr float kGap = 8.0f;

    const float avail_art_w = std::max(60.0f, panel_w - 2.0f * kPadX);
    const float avail_art_h = std::max(60.0f, panel_h - kPadTop - kPadBottom - kFooterH - kGap);
    const float art_size = std::min(avail_art_w, avail_art_h);
    const float art_x = panel_min.x + (panel_w - art_size) * 0.5f;
    const ImVec2 art_min(art_x, panel_min.y + kPadTop);
    const ImVec2 art_max(art_x + art_size, art_min.y + art_size);

    const bool light = IsLightTheme();
    const ImU32 cover_bg = light ? IM_COL32(242, 245, 250, 255) : IM_COL32(12, 14, 18, 255);
    const ImU32 cover_border = light ? IM_COL32(150, 162, 180, 220) : IM_COL32(0, 180, 220, 140);
    draw_list->AddRectFilled(art_min, art_max, cover_bg, 4.0f);
    draw_list->AddRect(art_min, art_max, cover_border, 4.0f, 0, 1.4f);

    const float disc_r = std::max(22.0f, art_size * 0.36f);
    const ImVec2 disc_center(art_min.x + art_size * 0.5f, art_min.y + art_size * 0.5f);
    if (light) {
        draw_list->AddCircleFilled(disc_center, disc_r, IM_COL32(224, 232, 244, 255), 48);
    }
    draw_list->AddCircle(disc_center, disc_r, light ? IM_COL32(55, 130, 215, 210) : IM_COL32(0, 210, 240, 150), 48, 1.8f);
    draw_list->AddCircle(disc_center, disc_r * 0.65f, light ? IM_COL32(110, 160, 215, 130) : IM_COL32(0, 160, 195, 75), 36, 1.0f);
    draw_list->AddCircle(disc_center, disc_r * 0.28f, light ? IM_COL32(70, 140, 215, 180) : IM_COL32(0, 210, 240, 120), 28, 1.2f);
    draw_list->AddCircleFilled(disc_center, disc_r * 0.13f, cover_bg);

    // Compact 2-line album info footer underneath the cover
    const float footer_w = std::max(100.0f, panel_w - 2.0f * kPadX);
    const float footer_y = panel_max.y - kPadBottom - kFooterH;
    ImGui::SetCursorScreenPos(ImVec2(panel_min.x + kPadX, footer_y));
    ImGui::BeginChild("##CdCoverFooter", ImVec2(footer_w, kFooterH), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground);
    {
        const float btn_w = 94.0f;
        const float text_max_w = std::max(24.0f, footer_w - btn_w - 8.0f);
        const ImVec2 child_pos = ImGui::GetCursorScreenPos();
        ImGui::PushClipRect(child_pos, ImVec2(child_pos.x + text_max_w, child_pos.y + kFooterH), true);
        ImGui::TextColored(
            light ? ImVec4(0.04f, 0.32f, 0.75f, 1.0f) : ImVec4(0.0f, 0.90f, 1.0f, 1.0f),
            "%s", model.album_title().c_str());
        ImGui::TextColored(
            light ? ImVec4(0.16f, 0.20f, 0.28f, 1.0f) : ImVec4(0.75f, 0.79f, 0.85f, 1.0f),
            "%s  |  %d tracks",
            model.artist_name().c_str(), model.total_tracks());
        ImGui::PopClipRect();

        ImGui::SetCursorPos(ImVec2(std::max(0.0f, footer_w - btn_w), 8.0f));
        if (ImGui::SmallButton("Disc Info...")) {
            model.set_active_eject_screen(EjectMenuScreen::DiskInfo);
            model.open_eject_menu();
        }
    }
    ImGui::EndChild();

    ImGui::SetCursorScreenPos(panel_min);
    ImGui::Dummy(ImVec2(panel_w, panel_h));
}

} // namespace mycds::gui
