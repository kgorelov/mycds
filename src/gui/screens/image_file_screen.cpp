#include "gui/screens/image_file_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "gui/artwork_draw.h"
#include "gui/cd_ui_style.h"
#include "gui/screens/eject_menu_common.h"
#include "library/disc_importer.hpp"
#include "library/library_error.hpp"

namespace mycds::gui {

void RenderImageFileScreen(GuiSessionState& session, bool just_entered, const UiTheme& theme) {
    auto& state = session.image_screen;
    auto& browser = state.browser;
    auto& model = session.model;

    if (!state.initialized) {
        state.initialized = true;
        std::error_code ec;
        const std::string& saved_dir = session.persistent.last_visited_dir;
        if (!saved_dir.empty() && std::filesystem::is_directory(saved_dir, ec)) {
            browser = FileBrowserState(saved_dir);
        } else {
            browser = FileBrowserState();
        }
        state.synced_dir.clear();
        state.parent_selected = false;
    }

    if (state.synced_dir != browser.current_dir()) {
        const bool user_navigated = !state.synced_dir.empty();
        state.synced_dir = browser.current_dir();
        std::snprintf(state.path_buf, sizeof(state.path_buf), "%s", state.synced_dir.string().c_str());
        state.parent_selected = false;
        if (user_navigated) {
            session.persistent.last_visited_dir = state.synced_dir.string();
            session.save_persistent_state();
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

    // Navigation bar: Load Image, Home, Root, Up, Refresh, View Toggle, Show all files
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const ImVec2 nav_pos = ImGui::GetCursorScreenPos();
    const bool can_load = !browser.selected_file().empty();
    constexpr float kLoadBtnW = 142.0f;
    constexpr float kImportBtnW = 152.0f;
    constexpr float kIconBtnW = 36.0f;
    constexpr float kIconBtnH = 32.0f;
    constexpr float kIconGap = 6.0f;

    float cur_x = nav_pos.x;
    if (RenderHardwareTextButton("##BtnLoadImage", "Load Image",
                                 ImVec2(cur_x, nav_pos.y), ImVec2(kLoadBtnW, kIconBtnH),
                                 theme, false, can_load)) {
        try_load_selected(browser.selected_file());
    }
    cur_x += kLoadBtnW + 8.0f;

    const auto cached_import_targets = session.library_screen.manager.importTargetLibraries();
    const bool has_import_target = !cached_import_targets.empty();
    const bool can_import = can_load && has_import_target;
    if (RenderHardwareTextButton("##BtnImportImage", "Import to Library",
                                 ImVec2(cur_x, nav_pos.y), ImVec2(kImportBtnW, kIconBtnH),
                                 theme, false, can_import)) {
        session.library_screen.manager.refreshOnlineStatus();
        const auto targets = session.library_screen.manager.importTargetLibraries();
        if (targets.empty()) {
            state.import_status = "Import failed: no enabled, online, writable library has Import enabled.";
            state.import_status_is_error = true;
        } else {
            mycds::library::DiscImporter importer;
            std::size_t imported_count = 0;
            std::size_t already_exists_count = 0;
            std::size_t failed_count = 0;
            bool refresh_selected = (session.library_screen.selected_library_id == "__all__");
            std::string disc_label;
            std::string last_error;
            std::string single_target_name;

            for (auto* target : targets) {
                single_target_name = target->config.displayName;
                try {
                    const auto res = importer.importImage(
                        *target->library,
                        mycds::library::ImportOptions{
                            .descriptorPath = browser.selected_file(),
                            .enrich = true,
                        });
                    if (disc_label.empty()) {
                        disc_label = (res.performer.empty() ? "Unknown" : res.performer) +
                            " - " + (res.title.empty() ? res.discUid.substr(0, 8) : res.title);
                    }
                    ++imported_count;
                    if (target->config.libraryId == session.library_screen.selected_library_id) {
                        refresh_selected = true;
                    }
                    try {
                        (void)session.library_screen.manager.syncLibrary(target->config.libraryId);
                    } catch (...) {
                    }
                } catch (const mycds::library::LibraryError& ex) {
                    if (ex.kind() == mycds::library::LibraryErrorKind::AlreadyExists) {
                        ++already_exists_count;
                    } else {
                        ++failed_count;
                        last_error = target->config.displayName + ": " + ex.what();
                    }
                } catch (const std::exception& ex) {
                    ++failed_count;
                    last_error = target->config.displayName + ": " + ex.what();
                }
            }

            if (refresh_selected && !session.library_screen.selected_library_id.empty()) {
                session.select_managed_library(session.library_screen.selected_library_id);
            }

            std::size_t skipped_offline = 0;
            for (const auto& m : session.library_screen.manager.libraries()) {
                if (m.config.enabled && m.config.importEnabled && !m.isMock &&
                    (!m.online || (m.library && m.library->getLibraryInfo().readOnly))) {
                    ++skipped_offline;
                }
            }

            std::string summary;
            if (targets.size() == 1U && imported_count == 1U) {
                summary = "Imported to '" + single_target_name + "': " + disc_label;
            } else if (imported_count > 0U) {
                summary = "Imported to " + std::to_string(imported_count) + " " +
                    (imported_count == 1U ? "library" : "libraries");
                if (!disc_label.empty()) summary += ": " + disc_label;
            } else if (already_exists_count > 0U && failed_count == 0U) {
                summary = "Already exists in " + std::to_string(already_exists_count) + " " +
                    (already_exists_count == 1U ? "library" : "libraries");
            } else {
                summary = "Import failed";
            }

            std::string details;
            if (imported_count > 0U && already_exists_count > 0U) {
                details += std::to_string(already_exists_count) + " already existed";
            }
            if (failed_count > 0U) {
                if (!details.empty()) details += ", ";
                details += std::to_string(failed_count) + " failed (" + last_error + ")";
            }
            if (skipped_offline > 0U) {
                if (!details.empty()) details += ", ";
                details += std::to_string(skipped_offline) + " offline/read-only skipped";
            }
            if (!details.empty()) {
                summary += " [" + details + "]";
            }

            state.import_status = std::move(summary);
            state.import_status_is_error = (failed_count > 0U && imported_count == 0U);
        }
    }
    if (can_load && !has_import_target && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Enable the 'Import' flag on at least one online writable library in Settings.");
    }
    cur_x += kImportBtnW + 12.0f;

    if (RenderHardwareIconButton("##ImgHome", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Home, "Home directory", theme)) {
        if (const char* home = std::getenv("HOME")) {
            browser.navigate_to(home);
            state.parent_selected = false;
        }
        ImGui::SetWindowFocus("##ImageBrowserList");
    }
    cur_x += kIconBtnW + kIconGap;

    if (RenderHardwareIconButton("##ImgRoot", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Root, "Root (/)", theme)) {
        browser.navigate_to("/");
        state.parent_selected = false;
        ImGui::SetWindowFocus("##ImageBrowserList");
    }
    cur_x += kIconBtnW + kIconGap;

    if (RenderHardwareIconButton("##ImgUp", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Up,
                                 "Parent directory (..)", theme, false, has_parent)) {
        browser.navigate_up();
        state.parent_selected = false;
        ImGui::SetWindowFocus("##ImageBrowserList");
    }
    cur_x += kIconBtnW + kIconGap;

    if (RenderHardwareIconButton("##ImgRefresh", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH), NavButtonIcon::Refresh, "Refresh", theme)) {
        browser.refresh();
        state.parent_selected = false;
        ImGui::SetWindowFocus("##ImageBrowserList");
    }
    cur_x += kIconBtnW + 12.0f;

    const char* view_tip = is_icon_view
        ? "View: Icons (click for List)"
        : "View: List (click for Icons)";
    if (RenderHardwareIconButton("##ImgViewToggle", ImVec2(cur_x, nav_pos.y),
                                 ImVec2(kIconBtnW, kIconBtnH),
                                 is_icon_view ? NavButtonIcon::ViewIcons : NavButtonIcon::ViewList,
                                 view_tip, theme, is_icon_view)) {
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
        state.parent_selected = false;
        ImGui::SetWindowFocus("##ImageBrowserList");
    }

    ImGui::SetCursorScreenPos(ImVec2(nav_pos.x, nav_pos.y + 42.0f));

    // Path input bar
    ImGui::SetNextItemWidth(std::max(180.0f, avail_w - 86.0f));
    {
        ScopedSearchBarStyle search_style(theme);
        if (ImGui::InputText("##BrowserPath", state.path_buf, sizeof(state.path_buf),
                             ImGuiInputTextFlags_EnterReturnsTrue)) {
            browser.navigate_to(std::filesystem::path(state.path_buf));
            state.parent_selected = false;
            ImGui::SetWindowFocus("##ImageBrowserList");
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Go", ImVec2(72.0f, 0.0f))) {
        browser.navigate_to(std::filesystem::path(state.path_buf));
        state.parent_selected = false;
        ImGui::SetWindowFocus("##ImageBrowserList");
    }

    // Active substring filter bar / import status banner
    if (!state.import_status.empty()) {
        const ImVec4 col = state.import_status_is_error
            ? ImVec4(0.95f, 0.42f, 0.38f, 1.0f)
            : theme.content.text_accent;
        ImGui::TextColored(col, "%s", state.import_status.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Dismiss##ImportStatus")) {
            state.import_status.clear();
        }
    } else if (!browser.filter_query().empty()) {
        ImGui::TextColored(theme.content.text_accent, "Filter: \"%s\"",
                           browser.filter_query().c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear")) {
            browser.clear_filter_query();
            state.parent_selected = false;
            ImGui::SetWindowFocus("##ImageBrowserList");
        }
    } else {
        ImGui::Spacing();
    }

    // Directory & file list / icon grid
    const float list_height = std::max(160.0f, ImGui::GetContentRegionAvail().y - 34.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.content.panel_child_bg);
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
                        state.parent_selected = true;
                    }
                    return;
                }
                if (state.parent_selected) {
                    if (step > 0) {
                        state.parent_selected = false;
                        const int target = std::clamp(step - 1, 0, static_cast<int>(entries.size()) - 1);
                        browser.select_entry(static_cast<std::size_t>(target));
                    }
                } else {
                    const int cur = browser.selected_index().has_value()
                        ? static_cast<int>(*browser.selected_index())
                        : 0;
                    if (cur + step < 0 && has_parent) {
                        state.parent_selected = true;
                    } else {
                        browser.move_selection(step);
                    }
                }
                scroll_to_selection = true;
            };

            if (io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
                browser.navigate_up();
                state.parent_selected = false;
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
                if (state.parent_selected) {
                    browser.navigate_up();
                    state.parent_selected = false;
                } else if (browser.selected_index().has_value()) {
                    if (browser.activate_entry(*browser.selected_index())) {
                        try_load_selected(browser.selected_file());
                    }
                    state.parent_selected = false;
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
                state.parent_selected = false;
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
                    state.parent_selected = false;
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
                    ? state.parent_selected
                    : (!state.parent_selected && browser.selected_index().has_value() && (*browser.selected_index() == entry_idx));

                ImGui::PushID(item_idx);
                ImGui::InvisibleButton("##BrowserIconCard", ImVec2(kCardW, kCardH));
                const bool hovered = ImGui::IsItemHovered();
                const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
                const bool double_clicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                ImGui::PopID();

                if (clicked) {
                    ImGui::SetWindowFocus("##ImageBrowserList");
                    if (is_parent_item) {
                        state.parent_selected = true;
                    } else {
                        state.parent_selected = false;
                        browser.select_entry(entry_idx);
                    }
                }
                if (double_clicked) {
                    if (is_parent_item) {
                        browser.navigate_up();
                        state.parent_selected = false;
                    } else if (browser.activate_entry(entry_idx)) {
                        try_load_selected(browser.selected_file());
                    }
                }
                if (is_selected && scroll_to_selection) {
                    ImGui::SetScrollHereY(0.5f);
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

                const bool is_dir = is_parent_item || entries[entry_idx].isDirectory;
                const bool is_img = !is_parent_item && !is_dir &&
                    FileBrowserState::is_supported_image_extension(entries[entry_idx].path);

                DrawBrowserEntryIcon(draw_list,
                                     ImVec2(card_min.x + kCardW * 0.5f, card_min.y + 42.0f),
                                     is_parent_item, is_dir, is_img, theme, card_state);

                const std::string& label = is_parent_item ? std::string("..") : entries[entry_idx].name;
                const ImU32 name_col = is_selected
                    ? theme.controls.icon_accent.active
                    : (is_img ? ImGui::ColorConvertFloat4ToU32(content.text_accent) : content.card_title);
                DrawCenteredText(draw_list, font, font_sz,
                                 card_min.x + 8.0f, kCardW - 16.0f, card_min.y + 78.0f,
                                 name_col, label);

                const std::string sub = is_parent_item
                    ? "Parent Dir"
                    : (is_dir ? "Folder" : FormatFileSize(entries[entry_idx].fileSize));
                DrawCenteredText(draw_list, font, font_sz * 0.78f,
                                 card_min.x + 8.0f, kCardW - 16.0f, card_min.y + 101.0f,
                                 content.card_meta, sub);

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
                ImGui::TextColored(theme.content.text_accent, "[DIR]");

                ImGui::TableSetColumnIndex(1);
                if (ImGui::Selectable("..", state.parent_selected,
                                      ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                    state.parent_selected = true;
                    ImGui::SetWindowFocus("##ImageBrowserList");
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        browser.navigate_up();
                        state.parent_selected = false;
                    }
                }
                if (state.parent_selected && scroll_to_selection) {
                    ImGui::SetScrollHereY(0.5f);
                }

                ImGui::TableSetColumnIndex(2);
                ImGui::TextDisabled("--");
            }

            for (std::size_t i = 0; i < entries.size(); ++i) {
                const auto& entry = entries[i];
                const bool is_selected = !state.parent_selected &&
                    browser.selected_index().has_value() && (*browser.selected_index() == i);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                if (entry.isDirectory) {
                    ImGui::TextColored(theme.content.text_warning, "[DIR]");
                } else if (FileBrowserState::is_supported_image_extension(entry.path)) {
                    ImGui::TextColored(theme.content.text_accent, "[IMG]");
                } else {
                    ImGui::TextDisabled("[FILE]");
                }

                ImGui::TableSetColumnIndex(1);
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Selectable(entry.name.c_str(), is_selected,
                                      ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                    state.parent_selected = false;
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
        ImGui::TextColored(theme.content.text_error, "%s", browser.error_message().c_str());
    } else if (!browser.selected_file().empty()) {
        ImGui::TextColored(theme.content.text_accent, "Selected: %s",
                           browser.selected_file().filename().string().c_str());
    } else {
        ImGui::TextDisabled("Arrows/PgUp/PgDn to navigate, Enter to open/load, Backspace/Alt+Up for parent, type to filter.");
    }
}

} // namespace mycds::gui
