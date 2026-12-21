#include "gui/screens/settings_screen.h"

#include <algorithm>
#include <cstdio>

#include "gui/cd_ui_style.h"
#include "gui/engine/engine_registry.h"
#include "gui/screens/eject_menu_common.h"
#include "gui/theme/theme_registry.h"

namespace mycds::gui {

namespace {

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
    DrawBoldSettingLabel("UI Engine:");
    const auto& engine_descs = GetEngineRegistry().descriptors();
    int engine_idx = 0;
    for (int i = 0; i < static_cast<int>(engine_descs.size()); ++i) {
        if (engine_descs[static_cast<std::size_t>(i)].id == settings.ui_engine) {
            engine_idx = i;
            break;
        }
    }
    const char* engine_preview = engine_descs.empty()
        ? "Hi-Fi Component Rack"
        : engine_descs[static_cast<std::size_t>(engine_idx)].display_name.data();
    ImGui::SetNextItemWidth(combo_w);
    if (ImGui::BeginCombo("##UiEngine", engine_preview)) {
        for (int i = 0; i < static_cast<int>(engine_descs.size()); ++i) {
            const bool selected = (i == engine_idx);
            if (ImGui::Selectable(engine_descs[static_cast<std::size_t>(i)].display_name.data(), selected)) {
                settings.ui_engine = std::string(engine_descs[static_cast<std::size_t>(i)].id);
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::TextDisabled("Selects the layout engine, widgets, and hardware rendering style.");
    ImGui::Spacing();

    DrawBoldSettingLabel("Theme:");
    const auto& available_themes = GetThemeRegistry().themes();
    int theme_idx = 0;
    for (int i = 0; i < static_cast<int>(available_themes.size()); ++i) {
        if (available_themes[static_cast<std::size_t>(i)].id == settings.theme_id) {
            theme_idx = i;
            break;
        }
    }
    const char* theme_preview = available_themes.empty()
        ? "Dark (Brushed Charcoal)"
        : available_themes[static_cast<std::size_t>(theme_idx)].display_name.c_str();
    ImGui::SetNextItemWidth(combo_w);
    if (ImGui::BeginCombo("##Theme", theme_preview)) {
        for (int i = 0; i < static_cast<int>(available_themes.size()); ++i) {
            const bool selected = (i == theme_idx);
            const auto& th = available_themes[static_cast<std::size_t>(i)];
            if (ImGui::Selectable(th.display_name.c_str(), selected)) {
                settings.theme_id = th.id;
                settings.theme = (th.id == "light") ? AppTheme::Light : AppTheme::Dark;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::TextDisabled("Declarative color palette and surface material preset for the active UI engine.");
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

    DrawBoldSettingLabel("Interface Scale:");
    static constexpr const char* kUiScaleItems[] = {
        "80%",
        "90%",
        "100% (Default)",
        "110%",
        "120%"
    };
    static constexpr int kUiScaleValues[] = {80, 90, 100, 110, 120};
    constexpr int kNumUiScales = static_cast<int>(sizeof(kUiScaleValues) / sizeof(kUiScaleValues[0]));
    const int normalized_scale = normalize_ui_scale_percent(settings.ui_scale_percent);
    int ui_scale_idx = (normalized_scale - kMinUiScalePercent) / kUiScaleStepPercent;
    if (ui_scale_idx < 0 || ui_scale_idx >= kNumUiScales) {
        ui_scale_idx = 2;
    }
    ImGui::SetNextItemWidth(combo_w);
    if (ImGui::Combo("##UiScale", &ui_scale_idx, kUiScaleItems, kNumUiScales)) {
        settings.ui_scale_percent = kUiScaleValues[ui_scale_idx];
        changed = true;
    }
    ImGui::TextDisabled("Scales the entire player interface and window dimensions proportionally.");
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

} // namespace

void RenderSettingsScreen(GuiSessionState& session, const UiTheme& theme) {
    auto& state = session.settings_screen;
    auto& model = session.model;

    struct SettingsTab {
        const char* label;
        void (*render)(AppSettings&, bool&);
    };
    constexpr SettingsTab kTabs[] = {
        {"Playback", RenderPlaybackSettingsTab},
        {"Interface", RenderInterfaceSettingsTab},
    };
    constexpr int kNumTabs = static_cast<int>(sizeof(kTabs) / sizeof(kTabs[0]));

    const ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && !io.KeyAlt && !io.KeySuper) {
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false)) {
            state.active_tab = (state.active_tab + kNumTabs - 1) % kNumTabs;
        } else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false)) {
            state.active_tab = (state.active_tab + 1) % kNumTabs;
        }
    }

    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    AppSettings settings = model.app_settings();
    bool changed = false;

    constexpr float kTabW = 160.0f;
    constexpr float kTabH = 36.0f;
    constexpr float kTabGap = 10.0f;
    const ImVec2 tab_pos = ImGui::GetCursorScreenPos();
    for (int i = 0; i < kNumTabs; ++i) {
        char id_buf[32];
        std::snprintf(id_buf, sizeof(id_buf), "##SettingsTab%d", i);
        const ImVec2 btn_pos(tab_pos.x + static_cast<float>(i) * (kTabW + kTabGap), tab_pos.y);
        if (RenderHardwareTextButton(id_buf, kTabs[i].label, btn_pos, ImVec2(kTabW, kTabH), theme, state.active_tab == i)) {
            state.active_tab = i;
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(tab_pos.x, tab_pos.y + kTabH + 10.0f));

    const float status_h = state.status_message.empty() ? 0.0f : (ImGui::GetTextLineHeightWithSpacing() + 8.0f);
    const float content_h = std::max(120.0f, ImGui::GetContentRegionAvail().y - status_h);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.content.panel_child_bg);
    ImGui::BeginChild("##SettingsTabContent", ImVec2(0.0f, content_h), true);
    {
        kTabs[state.active_tab].render(settings, changed);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    if (changed) {
        model.set_app_settings(settings);
        const auto cfg_path = default_settings_path();
        if (save_app_settings(cfg_path, settings)) {
            state.status_message = "Settings saved to " + cfg_path.string();
        } else {
            state.status_message = "Settings updated in memory (could not write " + cfg_path.string() + ").";
        }
    }

    if (!state.status_message.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(theme.content.text_success, "%s", state.status_message.c_str());
    }
    ImGui::PopFont();
}

} // namespace mycds::gui
