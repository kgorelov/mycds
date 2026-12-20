#include "gui/screens/about_screen.h"

#include "imgui.h"

namespace mycds::gui {

void RenderAboutScreen(const UiTheme& theme) {
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.content.panel_child_bg);
    ImGui::BeginChild("##AboutContent", ImVec2(0.0f, 0.0f), true);
    {
        ImGui::TextColored(theme.content.text_accent, "MyCDs");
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

        ImGui::TextColored(theme.content.text_section_header, "Author:");
        ImGui::SameLine();
        ImGui::TextUnformatted("Kirill Gorelov");

        ImGui::TextColored(theme.content.text_section_header, "Version:");
        ImGui::SameLine();
        ImGui::TextUnformatted("0.1.0");

        ImGui::TextColored(theme.content.text_section_header, "GitHub:");
        ImGui::SameLine();
        ImGui::TextLinkOpenURL("https://github.com/kgorelov/mycds");

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::TextColored(theme.content.text_accent, "Eject Menu Shortcuts");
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

} // namespace mycds::gui
