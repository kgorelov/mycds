#include "gui/screens/settings_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include "gui/artwork_draw.h"
#include "gui/cd_ui_style.h"
#include "gui/engine/engine_registry.h"
#include "gui/screens/eject_menu_common.h"
#include "gui/theme/theme_registry.h"
#include "library/local_library.hpp"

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

void open_add_library_dialog(GuiSessionState& session) {
    auto& dlg = session.settings_screen.library_dialog;
    dlg.open = true;
    dlg.request_open_popup = true;
    dlg.is_edit_mode = false;
    dlg.request_open_confirm_create = false;
    dlg.editing_library_id.clear();
    dlg.original_path.clear();
    dlg.library_type_idx = 0;
    dlg.name_buf[0] = '\0';
    dlg.enabled = true;
    dlg.import_enabled = true;
    dlg.error_message.clear();
    dlg.parent_selected = false;
    dlg.focus_browser = true;
    dlg.selected_dir_idx.reset();
    dlg.icon_view = (session.model.app_settings().file_browser_view == FileBrowserViewMode::Icons);

    std::error_code ec;
    const std::string& saved_dir = session.persistent.last_visited_dir;
    if (!saved_dir.empty() && std::filesystem::is_directory(saved_dir, ec)) {
        dlg.browser = FileBrowserState(saved_dir);
    } else {
        dlg.browser = FileBrowserState();
    }
    dlg.synced_dir = dlg.browser.current_dir();
    std::snprintf(dlg.path_buf, sizeof(dlg.path_buf), "%s", dlg.synced_dir.string().c_str());
}

void open_edit_library_dialog(GuiSessionState& session, const mycds::library::ManagedLibrary& entry) {
    auto& dlg = session.settings_screen.library_dialog;
    dlg.open = true;
    dlg.request_open_popup = true;
    dlg.is_edit_mode = true;
    dlg.request_open_confirm_create = false;
    dlg.editing_library_id = entry.config.libraryId;
    dlg.original_path = entry.config.path;
    dlg.library_type_idx = entry.isMock ? 1 : 0;
    std::snprintf(dlg.name_buf, sizeof(dlg.name_buf), "%s", entry.config.displayName.c_str());
    std::snprintf(dlg.path_buf, sizeof(dlg.path_buf), "%s", entry.config.path.c_str());
    dlg.enabled = entry.config.enabled;
    dlg.import_enabled = entry.config.importEnabled;
    dlg.error_message.clear();
    dlg.parent_selected = false;
    dlg.focus_browser = true;
    dlg.selected_dir_idx.reset();
    dlg.icon_view = (session.model.app_settings().file_browser_view == FileBrowserViewMode::Icons);

    std::error_code ec;
    if (!entry.config.path.empty() && std::filesystem::is_directory(entry.config.path, ec)) {
        dlg.browser = FileBrowserState(entry.config.path);
    } else {
        dlg.browser = FileBrowserState();
    }
    dlg.synced_dir = dlg.browser.current_dir();
}

void refresh_active_library_after_change(
    GuiSessionState& session,
    std::string_view changed_id,
    bool now_enabled) {
    auto& manager = session.library_screen.manager;
    const std::string& active_id = session.library_screen.selected_library_id;
    if (active_id == "__all__") {
        session.select_managed_library("__all__");
        return;
    }
    if (active_id == changed_id) {
        if (now_enabled) {
            session.select_managed_library(changed_id);
            return;
        }
        for (const auto& m : manager.libraries()) {
            if (m.config.enabled) {
                session.select_managed_library(m.config.libraryId);
                return;
            }
        }
        session.select_managed_library("");
        return;
    }
    if (now_enabled && active_id.empty()) {
        session.select_managed_library(changed_id);
    }
}

void commit_library_dialog(
    GuiSessionState& session,
    AppSettings& settings,
    bool create_if_empty,
    bool& changed) {
    auto& state = session.settings_screen;
    auto& dlg = state.library_dialog;
    auto& manager = session.library_screen.manager;
    const bool is_mock_type = (dlg.library_type_idx == 1);

    try {
        if (is_mock_type) {
            if (dlg.is_edit_mode) {
                manager.renameLibrary(dlg.editing_library_id, dlg.name_buf);
                manager.setLibraryEnabled(dlg.editing_library_id, dlg.enabled);
                state.selected_library_id = dlg.editing_library_id;
                refresh_active_library_after_change(session, dlg.editing_library_id, dlg.enabled);
                state.status_message = "Updated library settings.";
            } else {
                auto& entry = manager.addMockLibrary(dlg.name_buf, {}, dlg.enabled);
                state.selected_library_id = entry.config.libraryId;
                refresh_active_library_after_change(session, entry.config.libraryId, entry.config.enabled);
                state.status_message = "Added library: " + entry.config.displayName;
            }
        } else {
            const std::filesystem::path target_path(dlg.path_buf);
            if (dlg.is_edit_mode) {
                const bool path_unchanged = (target_path.string() == dlg.original_path);
                if (path_unchanged) {
                    manager.renameLibrary(dlg.editing_library_id, dlg.name_buf);
                    manager.setLibraryEnabled(dlg.editing_library_id, dlg.enabled);
                    manager.setLibraryImportEnabled(dlg.editing_library_id, dlg.import_enabled);
                    state.selected_library_id = dlg.editing_library_id;
                    refresh_active_library_after_change(session, dlg.editing_library_id, dlg.enabled);
                    state.status_message = "Updated library settings.";
                } else {
                    const auto inspection = mycds::library::inspect_local_library_path(target_path);
                    if (inspection.status == mycds::library::LocalLibraryPathStatus::EmptyDirectory &&
                        !create_if_empty) {
                        dlg.request_open_confirm_create = true;
                        return;
                    }
                    const bool should_create =
                        (inspection.status == mycds::library::LocalLibraryPathStatus::EmptyDirectory &&
                         create_if_empty);
                    const bool was_active =
                        (session.library_screen.selected_library_id == dlg.editing_library_id);
                    manager.removeLibrary(dlg.editing_library_id);
                    auto& entry = manager.addOrOpenLocalLibrary(
                        target_path, dlg.name_buf, should_create, {}, dlg.enabled, dlg.import_enabled);
                    state.selected_library_id = entry.config.libraryId;
                    if (was_active) {
                        if (entry.config.enabled) {
                            session.select_managed_library(entry.config.libraryId);
                        } else {
                            refresh_active_library_after_change(session, dlg.editing_library_id, false);
                        }
                    } else {
                        refresh_active_library_after_change(session, entry.config.libraryId, entry.config.enabled);
                    }
                    state.status_message = "Updated library: " + entry.config.displayName;
                }
            } else {
                const auto inspection = mycds::library::inspect_local_library_path(target_path);
                if (inspection.status == mycds::library::LocalLibraryPathStatus::EmptyDirectory &&
                    !create_if_empty) {
                    dlg.request_open_confirm_create = true;
                    return;
                }
                const bool should_create =
                    (inspection.status == mycds::library::LocalLibraryPathStatus::EmptyDirectory &&
                     create_if_empty);
                auto& entry = manager.addOrOpenLocalLibrary(
                    target_path, dlg.name_buf, should_create, {}, dlg.enabled, dlg.import_enabled);
                state.selected_library_id = entry.config.libraryId;
                refresh_active_library_after_change(session, entry.config.libraryId, entry.config.enabled);
                state.status_message = should_create
                    ? ("Created library: " + entry.config.displayName)
                    : ("Added library: " + entry.config.displayName);
            }
        }

        session.sync_configured_libraries_to_settings(settings);
        changed = true;
        dlg.open = false;
        dlg.error_message.clear();
        ImGui::CloseCurrentPopup();
    } catch (const std::exception& ex) {
        dlg.error_message = ex.what();
    }
}

void RenderLibraryFolderBrowser(LibraryDialogState& dlg, const UiTheme& theme, float browser_h) {
    auto& browser = dlg.browser;
    const bool has_parent = browser.current_dir().has_parent_path() &&
        browser.current_dir().parent_path() != browser.current_dir();

    // Sync path bar when the user navigates via the folder browser.
    if (dlg.synced_dir != browser.current_dir()) {
        dlg.synced_dir = browser.current_dir();
        std::snprintf(dlg.path_buf, sizeof(dlg.path_buf), "%s", dlg.synced_dir.string().c_str());
        dlg.parent_selected = false;
        dlg.selected_dir_idx.reset();
    }

    const ImVec2 nav_pos = ImGui::GetCursorScreenPos();
    constexpr float kIconBtnW = 34.0f;
    constexpr float kIconBtnH = 30.0f;
    constexpr float kIconGap = 6.0f;
    float cur_x = nav_pos.x;

    if (RenderHardwareIconButton("##LibDlgHome", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Home,
                                 "Home directory", theme)) {
        if (const char* home = std::getenv("HOME")) {
            browser.navigate_to(home);
            dlg.parent_selected = false;
            dlg.selected_dir_idx.reset();
            dlg.focus_browser = true;
        }
    }
    cur_x += kIconBtnW + kIconGap;

    if (RenderHardwareIconButton("##LibDlgRoot", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Root,
                                 "Root (/)", theme)) {
        browser.navigate_to("/");
        dlg.parent_selected = false;
        dlg.selected_dir_idx.reset();
        dlg.focus_browser = true;
    }
    cur_x += kIconBtnW + kIconGap;

    if (RenderHardwareIconButton("##LibDlgUp", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Up,
                                 "Parent directory (..)", theme, false, has_parent)) {
        browser.navigate_up();
        dlg.parent_selected = false;
        dlg.selected_dir_idx.reset();
        dlg.focus_browser = true;
    }
    cur_x += kIconBtnW + kIconGap;

    if (RenderHardwareIconButton("##LibDlgRefresh", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Refresh,
                                 "Refresh", theme)) {
        browser.refresh();
        dlg.parent_selected = false;
        dlg.selected_dir_idx.reset();
        dlg.focus_browser = true;
    }
    cur_x += kIconBtnW + 10.0f;

    const char* view_tip = dlg.icon_view
        ? "View: Icons (click for List)"
        : "View: List (click for Icons)";
    if (RenderHardwareIconButton("##LibDlgViewToggle", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH),
                                 dlg.icon_view ? NavButtonIcon::ViewIcons : NavButtonIcon::ViewList,
                                 view_tip, theme, dlg.icon_view)) {
        dlg.icon_view = !dlg.icon_view;
        dlg.focus_browser = true;
    }

    ImGui::SetCursorScreenPos(ImVec2(nav_pos.x, nav_pos.y + kIconBtnH + 6.0f));

    // Path input bar + Go
    const float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemWidth(std::max(160.0f, avail_w - 72.0f));
    {
        ScopedSearchBarStyle search_style(theme);
        if (ImGui::InputTextWithHint("##LibDlgPath", "/path/to/library",
                                     dlg.path_buf, sizeof(dlg.path_buf),
                                     ImGuiInputTextFlags_EnterReturnsTrue)) {
            std::error_code ec;
            if (std::filesystem::is_directory(dlg.path_buf, ec)) {
                browser.navigate_to(std::filesystem::path(dlg.path_buf));
                dlg.synced_dir = browser.current_dir();
                dlg.focus_browser = true;
            }
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Go##LibDlgGo", ImVec2(64.0f, 0.0f))) {
        std::error_code ec;
        if (std::filesystem::is_directory(dlg.path_buf, ec)) {
            browser.navigate_to(std::filesystem::path(dlg.path_buf));
            dlg.synced_dir = browser.current_dir();
            dlg.focus_browser = true;
        }
    }

    // Active substring filter bar (matches Image/File screen UX)
    if (!browser.filter_query().empty()) {
        ImGui::TextColored(theme.content.text_accent, "Filter: \"%s\"",
                           browser.filter_query().c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear##LibDlgFilter")) {
            browser.clear_filter_query();
            dlg.parent_selected = false;
            dlg.selected_dir_idx.reset();
            dlg.focus_browser = true;
        }
    } else {
        ImGui::Spacing();
    }

    // Subdirectory list / icon grid (already filtered by browser.filter_query())
    std::vector<const FileBrowserEntry*> dir_entries;
    for (const auto& entry : browser.entries()) {
        if (entry.isDirectory) {
            dir_entries.push_back(&entry);
        }
    }
    if (dlg.selected_dir_idx.has_value() && *dlg.selected_dir_idx >= dir_entries.size()) {
        if (dir_entries.empty()) {
            dlg.selected_dir_idx.reset();
        } else {
            dlg.selected_dir_idx = dir_entries.size() - 1u;
        }
    }

    const float filter_reserve = browser.filter_query().empty() ? 0.0f : ImGui::GetTextLineHeightWithSpacing();
    const float effective_h = std::max(120.0f, browser_h - filter_reserve);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.content.panel_child_bg);
    ImGui::BeginChild("##LibDlgBrowser", ImVec2(0.0f, effective_h), true,
                      ImGuiWindowFlags_NoNavInputs);
    {
        if (dlg.focus_browser) {
            ImGui::SetWindowFocus();
            dlg.focus_browser = false;
        }

        constexpr float kCardW = 132.0f;
        constexpr float kCardH = 104.0f;
        constexpr float kCardGap = 10.0f;
        constexpr float kGridPad = 8.0f;
        const int icon_cols = std::max(
            1,
            static_cast<int>((ImGui::GetContentRegionAvail().x - 2.0f * kGridPad + kCardGap) /
                             (kCardW + kCardGap)));

        ImGuiIO& io = ImGui::GetIO();
        bool scroll_to_selection = false;
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !io.WantTextInput) {
            auto move_step = [&](int step) {
                if (dir_entries.empty()) {
                    if (has_parent) {
                        dlg.parent_selected = true;
                        dlg.selected_dir_idx.reset();
                    }
                    return;
                }
                if (dlg.parent_selected) {
                    if (step > 0) {
                        dlg.parent_selected = false;
                        const int target = std::clamp(step - 1, 0, static_cast<int>(dir_entries.size()) - 1);
                        dlg.selected_dir_idx = static_cast<std::size_t>(target);
                    }
                } else if (!dlg.selected_dir_idx.has_value()) {
                    dlg.selected_dir_idx = (step >= 0) ? 0u : (dir_entries.size() - 1u);
                } else {
                    const int cur = static_cast<int>(*dlg.selected_dir_idx);
                    const int next = cur + step;
                    if (next < 0 && has_parent) {
                        dlg.parent_selected = true;
                        dlg.selected_dir_idx.reset();
                    } else {
                        dlg.selected_dir_idx = static_cast<std::size_t>(
                            std::clamp(next, 0, static_cast<int>(dir_entries.size()) - 1));
                    }
                }
                scroll_to_selection = true;
            };

            if (dlg.icon_view && ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
                move_step(-1);
            } else if (dlg.icon_view && ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
                move_step(1);
            } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
                move_step(dlg.icon_view ? -icon_cols : -1);
            } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
                move_step(dlg.icon_view ? icon_cols : 1);
            } else if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) {
                move_step(dlg.icon_view ? -(icon_cols * 3) : -10);
            } else if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) {
                move_step(dlg.icon_view ? (icon_cols * 3) : 10);
            } else if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) {
                if (dlg.parent_selected) {
                    browser.navigate_up();
                } else if (dlg.selected_dir_idx.has_value() && *dlg.selected_dir_idx < dir_entries.size()) {
                    browser.navigate_to(dir_entries[*dlg.selected_dir_idx]->path);
                }
                dlg.parent_selected = false;
                dlg.selected_dir_idx.reset();
                scroll_to_selection = true;
            } else if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) {
                if (!browser.filter_query().empty()) {
                    std::string q = browser.filter_query();
                    q.pop_back();
                    browser.set_filter_query(q);
                } else {
                    browser.navigate_up();
                }
                dlg.parent_selected = false;
                dlg.selected_dir_idx.reset();
                scroll_to_selection = true;
            }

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
                    dlg.parent_selected = false;
                    dlg.selected_dir_idx = 0u;
                    scroll_to_selection = true;
                }
            }
        }

        if (dlg.icon_view) {
            const ImVec2 origin = ImGui::GetCursorPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImFont* font = ImGui::GetFont();
            const float fsize = ImGui::GetFontSize();
            const std::size_t total_cards = (has_parent ? 1u : 0u) + dir_entries.size();

            for (std::size_t idx = 0; idx < total_cards; ++idx) {
                const bool is_parent = has_parent && (idx == 0);
                const std::size_t dir_idx = idx - (has_parent ? 1u : 0u);
                const FileBrowserEntry* entry = is_parent ? nullptr : dir_entries[dir_idx];
                const bool is_selected = is_parent
                    ? dlg.parent_selected
                    : (!dlg.parent_selected && dlg.selected_dir_idx.has_value() && *dlg.selected_dir_idx == dir_idx);
                const int col = static_cast<int>(idx) % icon_cols;
                const int row = static_cast<int>(idx) / icon_cols;

                ImGui::SetCursorPos(ImVec2(
                    origin.x + kGridPad + static_cast<float>(col) * (kCardW + kCardGap),
                    origin.y + kGridPad + static_cast<float>(row) * (kCardH + kCardGap)));
                const ImVec2 cmin = ImGui::GetCursorScreenPos();
                const ImVec2 cmax(cmin.x + kCardW, cmin.y + kCardH);
                ImGui::PushID(static_cast<int>(idx));
                ImGui::InvisibleButton("##DirCard", ImVec2(kCardW, kCardH));
                const bool hovered = ImGui::IsItemHovered();
                const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
                const bool dbl = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                ImGui::PopID();

                if (clicked) {
                    if (is_parent) {
                        dlg.parent_selected = true;
                        dlg.selected_dir_idx.reset();
                    } else {
                        dlg.parent_selected = false;
                        dlg.selected_dir_idx = dir_idx;
                    }
                }
                if (is_selected && scroll_to_selection) {
                    ImGui::SetScrollHereY(0.5f);
                }

                if (dbl) {
                    if (is_parent) {
                        browser.navigate_up();
                    } else if (entry) {
                        browser.navigate_to(entry->path);
                    }
                    break;
                }

                const WidgetState wst{.enabled = true, .hovered = hovered, .pressed = false, .active = is_selected};
                if (hovered || is_selected) {
                    dl->AddRectFilled(cmin, cmax, theme.content.card_bg.resolve(wst), 6.0f);
                    if (is_selected) {
                        DrawDiffusedRectOutline(dl, cmin, cmax, 6.0f,
                                                theme.controls.icon_accent.hovered, 1.5f, true, theme);
                    } else {
                        dl->AddRect(cmin, cmax, theme.content.card_border.resolve(wst), 6.0f, 0, 1.0f);
                    }
                }
                DrawBrowserEntryIcon(
                    dl,
                    ImVec2(cmin.x + kCardW * 0.5f, cmin.y + 38.0f),
                    is_parent,
                    true,
                    false,
                    theme,
                    wst);
                const std::string label = is_parent
                    ? ".."
                    : EllipsizeText(font, fsize, entry->name, kCardW - 10.0f);
                DrawCenteredText(dl, font, fsize, cmin.x, kCardW, cmax.y - 24.0f,
                                 theme.content.card_title, label);
            }
            const int rows = static_cast<int>((total_cards + static_cast<std::size_t>(icon_cols) - 1u) /
                                              static_cast<std::size_t>(icon_cols));
            ImGui::SetCursorPos(ImVec2(origin.x, origin.y + kGridPad + static_cast<float>(rows) * (kCardH + kCardGap)));
            ImGui::Dummy(ImVec2(1.0f, 1.0f));
        } else {
            if (has_parent) {
                if (ImGui::Selectable("[..]  Parent directory", dlg.parent_selected,
                                      ImGuiSelectableFlags_AllowDoubleClick)) {
                    dlg.parent_selected = true;
                    dlg.selected_dir_idx.reset();
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        browser.navigate_up();
                    }
                }
                if (dlg.parent_selected && scroll_to_selection) {
                    ImGui::SetScrollHereY(0.5f);
                }
            }
            for (std::size_t i = 0; i < dir_entries.size(); ++i) {
                const auto* entry = dir_entries[i];
                const bool is_selected =
                    !dlg.parent_selected && dlg.selected_dir_idx.has_value() && *dlg.selected_dir_idx == i;
                ImGui::PushID(static_cast<int>(i));
                const std::string label = "[DIR] " + entry->name;
                if (ImGui::Selectable(label.c_str(), is_selected,
                                      ImGuiSelectableFlags_AllowDoubleClick)) {
                    dlg.parent_selected = false;
                    dlg.selected_dir_idx = i;
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        browser.navigate_to(entry->path);
                        ImGui::PopID();
                        break;
                    }
                }
                if (is_selected && scroll_to_selection) {
                    ImGui::SetScrollHereY(0.5f);
                }
                ImGui::PopID();
            }
            if (dir_entries.empty()) {
                ImGui::Spacing();
                ImGui::TextDisabled(browser.filter_query().empty()
                                        ? "No subdirectories inside this folder."
                                        : "No folders match filter.");
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void RenderAddEditLibraryDialog(
    GuiSessionState& session,
    AppSettings& settings,
    const UiTheme& theme,
    bool& changed) {
    auto& dlg = session.settings_screen.library_dialog;

    if (dlg.request_open_popup) {
        ImGui::OpenPopup(dlg.is_edit_mode ? "Edit Library##LibModal" : "Add Library##LibModal");
        dlg.request_open_popup = false;
    }

    const char* modal_title = dlg.is_edit_mode ? "Edit Library##LibModal" : "Add Library##LibModal";
    const ImVec2 vp_size = ImGui::GetMainViewport()->Size;
    const float modal_w = std::max(520.0f, vp_size.x * 0.90f);
    const float modal_h = std::max(440.0f, vp_size.y * 0.90f);
    ImGui::SetNextWindowSize(ImVec2(modal_w, modal_h), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal(modal_title, &dlg.open, ImGuiWindowFlags_NoSavedSettings)) {
        // 1. Library Type
        const char* type_items[] = {"Local Filesystem", "Mock Library"};
        DrawBoldSettingLabel("Library Type:");
        ImGui::SetNextItemWidth(220.0f);
        ImGui::BeginDisabled(dlg.is_edit_mode);
        ImGui::Combo("##LibDlgType", &dlg.library_type_idx, type_items, 2);
        ImGui::EndDisabled();
        ImGui::Spacing();

        // 2. Display Name
        const bool is_mock_type = (dlg.library_type_idx == 1);
        if (is_mock_type) {
            dlg.import_enabled = false;
        }
        DrawBoldSettingLabel("Name:");
        ImGui::SetNextItemWidth(std::max(180.0f, ImGui::GetContentRegionAvail().x - 210.0f));
        ImGui::InputTextWithHint("##LibDlgName", "Display Name (optional)", dlg.name_buf, sizeof(dlg.name_buf));
        ImGui::SameLine();
        ImGui::Checkbox("Enabled", &dlg.enabled);
        ImGui::SameLine();
        ImGui::BeginDisabled(is_mock_type);
        ImGui::Checkbox("Import", &dlg.import_enabled);
        ImGui::EndDisabled();
        if (is_mock_type && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("Mock libraries cannot receive disc imports.");
        }
        ImGui::Spacing();

        bool can_submit = false;
        ImVec4 status_col = theme.content.text_secondary;
        std::string status_text;

        if (is_mock_type) {
            can_submit = true;
            status_col = theme.content.text_accent;
            status_text = "In-memory sample library with built-in discs and playlists.";
        } else {
            // 3. Local Library Path + embedded directory browser
            DrawBoldSettingLabel("Library Root Path:");
            const float footer_reserve = 92.0f;
            const float browser_h = std::max(140.0f, ImGui::GetContentRegionAvail().y - footer_reserve - 66.0f);
            RenderLibraryFolderBrowser(dlg, theme, browser_h);
            ImGui::Spacing();

            // 4. Live path validation
            const std::string path_str(dlg.path_buf);
            const bool path_unchanged_in_edit = dlg.is_edit_mode && (path_str == dlg.original_path);
            const auto inspection = mycds::library::inspect_local_library_path(path_str);
            status_text = inspection.detail;
            if (path_unchanged_in_edit) {
                can_submit = true;
                status_col = theme.content.text_accent;
                status_text = (inspection.status == mycds::library::LocalLibraryPathStatus::ExistingLibrary)
                    ? inspection.detail
                    : "Current library path unchanged (currently offline).";
            } else {
                switch (inspection.status) {
                    case mycds::library::LocalLibraryPathStatus::ExistingLibrary:
                        can_submit = true;
                        status_col = theme.content.text_success;
                        break;
                    case mycds::library::LocalLibraryPathStatus::EmptyDirectory:
                        can_submit = true;
                        status_col = theme.content.text_accent;
                        break;
                    case mycds::library::LocalLibraryPathStatus::DoesNotExist:
                    case mycds::library::LocalLibraryPathStatus::NotADirectory:
                    case mycds::library::LocalLibraryPathStatus::NonEmptyOtherDirectory:
                        can_submit = false;
                        status_col = ImVec4(0.95f, 0.45f, 0.40f, 1.0f);
                        break;
                }
            }
        }

        if (!dlg.error_message.empty()) {
            ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.40f, 1.0f), "%s", dlg.error_message.c_str());
        } else {
            ImGui::TextColored(status_col, "%s", status_text.c_str());
        }

        ImGui::Spacing();
        const char* submit_label = dlg.is_edit_mode ? "Save" : "Add";
        ImGui::BeginDisabled(!can_submit);
        if (ImGui::Button(submit_label, ImVec2(110.0f, 0.0f))) {
            commit_library_dialog(session, settings, false, changed);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(110.0f, 0.0f))) {
            dlg.open = false;
            dlg.error_message.clear();
            ImGui::CloseCurrentPopup();
        }

        // Confirmation prompt when selected directory is empty
        if (dlg.request_open_confirm_create) {
            ImGui::OpenPopup("Create New Library?##ConfirmEmptyLib");
            dlg.request_open_confirm_create = false;
        }
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::BeginPopupModal("Create New Library?##ConfirmEmptyLib", nullptr,
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
            ImGui::Text("The path is empty, create a new library?");
            ImGui::Spacing();
            if (ImGui::Button("Yes", ImVec2(90.0f, 0.0f))) {
                ImGui::CloseCurrentPopup();
                commit_library_dialog(session, settings, true, changed);
            }
            ImGui::SameLine();
            if (ImGui::Button("No", ImVec2(90.0f, 0.0f))) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        ImGui::EndPopup();
    }
}

void RenderLibrariesSettingsTab(GuiSessionState& session, AppSettings& settings, const UiTheme& theme, bool& changed) {
    auto& state = session.settings_screen;
    auto& manager = session.library_screen.manager;
    const auto& libs = manager.libraries();

    ImGui::Spacing();
    DrawBoldSettingLabel("Configured Libraries:");
    ImGui::Spacing();

    if (!libs.empty() && manager.findById(state.selected_library_id) == nullptr) {
        state.selected_library_id = libs.front().config.libraryId;
    }

    const float btn_row_h = 40.0f;
    const float table_h = std::max(140.0f, ImGui::GetContentRegionAvail().y - btn_row_h - 8.0f);

    if (ImGui::BeginTable("##LibrariesTable", 5,
                          ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                              ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, table_h))) {
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.28f);
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 72.0f);
        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 88.0f);
        ImGui::TableSetupColumn("Import", ImGuiTableColumnFlags_WidthFixed, 68.0f);
        ImGui::TableSetupColumn("Location", ImGuiTableColumnFlags_WidthStretch, 0.48f);
        ImGui::TableHeadersRow();

        for (std::size_t i = 0; i < libs.size(); ++i) {
            const auto& m = libs[i];
            const bool selected = (state.selected_library_id == m.config.libraryId);
            const bool is_active = (session.library_screen.selected_library_id == m.config.libraryId);

            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(static_cast<int>(i));
            const std::string display = is_active ? ("* " + m.config.displayName) : m.config.displayName;
            if (ImGui::Selectable(display.c_str(), selected,
                                  ImGuiSelectableFlags_SpanAllColumns |
                                      ImGuiSelectableFlags_AllowDoubleClick |
                                      ImGuiSelectableFlags_AllowOverlap)) {
                state.selected_library_id = m.config.libraryId;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    open_edit_library_dialog(session, m);
                }
            }

            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(m.isMock ? "Mock" : "Local");

            ImGui::TableSetColumnIndex(2);
            if (!m.config.enabled) {
                ImGui::TextDisabled("Disabled");
            } else if (m.online) {
                ImGui::TextColored(theme.content.text_success, "Online");
            } else {
                ImGui::TextColored(ImVec4(0.95f, 0.70f, 0.25f, 1.0f), "Offline");
            }

            ImGui::TableSetColumnIndex(3);
            const bool is_read_only = m.library && m.library->getLibraryInfo().readOnly;
            const bool import_toggleable = !m.isMock && !is_read_only;
            bool import_flag = m.config.importEnabled;
            ImGui::BeginDisabled(!import_toggleable);
            if (ImGui::Checkbox("##LibImportFlag", &import_flag)) {
                manager.setLibraryImportEnabled(m.config.libraryId, import_flag);
                session.sync_configured_libraries_to_settings(settings);
                changed = true;
                state.status_message = import_flag
                    ? ("Enabled import for '" + m.config.displayName + "'.")
                    : ("Disabled import for '" + m.config.displayName + "'.");
            }
            ImGui::EndDisabled();
            if (!import_toggleable && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip(m.isMock
                    ? "Mock libraries cannot receive disc imports."
                    : "Read-only libraries cannot receive disc imports.");
            }
            ImGui::PopID();

            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(m.config.path.c_str());
        }
        ImGui::EndTable();
    }

    ImGui::Spacing();

    const mycds::library::ManagedLibrary* selected = manager.findById(state.selected_library_id);
    const bool has_selected = (selected != nullptr);
    const bool is_enabled = (selected != nullptr && selected->config.enabled);

    if (ImGui::Button("Add...", ImVec2(92.0f, 0.0f))) {
        open_add_library_dialog(session);
    }

    ImGui::SameLine();
    ImGui::BeginDisabled(!has_selected);
    if (ImGui::Button("Edit...", ImVec2(92.0f, 0.0f)) && selected) {
        open_edit_library_dialog(session, *selected);
    }
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::BeginDisabled(!has_selected);
    if (ImGui::Button(is_enabled ? "Disable" : "Enable", ImVec2(96.0f, 0.0f)) && selected) {
        const std::string target_id = selected->config.libraryId;
        const bool next_enabled = !selected->config.enabled;
        manager.setLibraryEnabled(target_id, next_enabled);
        refresh_active_library_after_change(session, target_id, next_enabled);
        session.sync_configured_libraries_to_settings(settings);
        changed = true;
        state.status_message = next_enabled ? "Library enabled." : "Library disabled.";
    }
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::BeginDisabled(!has_selected);
    if (ImGui::Button("Remove", ImVec2(96.0f, 0.0f)) && selected) {
        const std::string remove_id = selected->config.libraryId;
        manager.removeLibrary(remove_id);
        refresh_active_library_after_change(session, remove_id, false);
        state.selected_library_id.clear();
        session.sync_configured_libraries_to_settings(settings);
        changed = true;
        state.status_message = "Library removed.";
    }
    ImGui::EndDisabled();

    const bool can_rescan = has_selected && !selected->isMock && selected->online && selected->library;
    ImGui::SameLine();
    ImGui::BeginDisabled(!can_rescan);
    if (ImGui::Button("Rescan", ImVec2(96.0f, 0.0f)) && selected) {
        try {
            if (auto* local = dynamic_cast<mycds::library::LocalLibrary*>(selected->library.get())) {
                const auto report = local->rescan();
                if (session.library_screen.selected_library_id == selected->config.libraryId) {
                    session.select_managed_library(selected->config.libraryId);
                }
                state.status_message = "Rescanned '" + selected->config.displayName +
                    "': " + std::to_string(report.discCount) + " discs.";
            }
        } catch (const std::exception& ex) {
            state.status_message = std::string("Rescan failed: ") + ex.what();
        }
    }
    ImGui::EndDisabled();

    RenderAddEditLibraryDialog(session, settings, theme, changed);
}

} // namespace

void RenderSettingsScreen(GuiSessionState& session, const UiTheme& theme) {
    auto& state = session.settings_screen;
    auto& model = session.model;

    static constexpr const char* kTabLabels[] = {
        "Playback",
        "Interface",
        "Libraries",
    };
    constexpr int kNumTabs = static_cast<int>(sizeof(kTabLabels) / sizeof(kTabLabels[0]));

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
        if (RenderHardwareTextButton(id_buf, kTabLabels[i], btn_pos, ImVec2(kTabW, kTabH), theme, state.active_tab == i)) {
            state.active_tab = i;
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(tab_pos.x, tab_pos.y + kTabH + 10.0f));

    const float status_h = state.status_message.empty() ? 0.0f : (ImGui::GetTextLineHeightWithSpacing() + 8.0f);
    const float content_h = std::max(120.0f, ImGui::GetContentRegionAvail().y - status_h);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.content.panel_child_bg);
    ImGui::BeginChild("##SettingsTabContent", ImVec2(0.0f, content_h), true);
    {
        if (state.active_tab == 0) {
            RenderPlaybackSettingsTab(settings, changed);
        } else if (state.active_tab == 1) {
            RenderInterfaceSettingsTab(settings, changed);
        } else {
            RenderLibrariesSettingsTab(session, settings, theme, changed);
        }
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
