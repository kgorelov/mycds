#include "gui/app/gui_application.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string_view>

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include "gui/app/font_manager.h"
#include "gui/app/input_shortcuts.h"
#include "gui/cd_brushed_metal.h"
#include "gui/cd_controls_widget.h"
#include "gui/cd_cover_widget.h"
#include "gui/cd_display_widget.h"
#include "gui/cd_eject_menu_widget.h"
#include "gui/cd_layout.h"
#include "gui/cd_playlist_widget.h"
#include "gui/cd_ui_style.h"
#include "gui/cd_volume_meter_widget.h"
#include "gui/state/gui_session_state.h"
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

namespace mycds::gui {

namespace {

constexpr int kBorderlessResizeCornerSize = 18;

struct BorderlessHitTestState {
    bool is_wayland{false};
    bool allow_drag{false};
    LayoutMode layout_mode{LayoutMode::Dynamic};
};

bool is_in_bottom_right_resize_corner(SDL_Window* window, int x, int y) {
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) {
        return false;
    }
    int w = 0;
    int h = 0;
    SDL_GetWindowSize(window, &w, &h);
    return x >= (w - kBorderlessResizeCornerSize) &&
           y >= (h - kBorderlessResizeCornerSize);
}

SDL_HitTestResult SDLCALL borderless_hit_test(SDL_Window* win,
                                              const SDL_Point* area,
                                              void* data) {
    const auto* state = static_cast<const BorderlessHitTestState*>(data);
    if (is_in_bottom_right_resize_corner(win, area->x, area->y)) {
        if (state) {
            if (state->layout_mode == LayoutMode::Horizontal) {
                return SDL_HITTEST_RESIZE_RIGHT;
            }
            if (state->layout_mode == LayoutMode::Vertical) {
                return SDL_HITTEST_RESIZE_BOTTOM;
            }
        }
        return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
    }
    if (state && state->is_wayland && state->allow_drag) {
        return SDL_HITTEST_DRAGGABLE;
    }
    return SDL_HITTEST_NORMAL;
}

void apply_window_layout_geometry(SDL_Window* window,
                                  LayoutMode layout_mode,
                                  BorderlessHitTestState& hit_test_state,
                                  bool reset_to_default_size) {
    const WindowLayoutGeometry geom = compute_window_layout_geometry(layout_mode);
    hit_test_state.layout_mode = layout_mode;

    SDL_SetWindowMinimumSize(window, geom.min_width, geom.min_height);
    SDL_SetWindowMaximumSize(window, geom.max_width, geom.max_height);

    if (reset_to_default_size && layout_mode != LayoutMode::Dynamic) {
        SDL_SetWindowSize(window, geom.default_width, geom.default_height);
    }
}

void draw_borderless_resize_grip(ImDrawList* draw_list,
                                 const ImGuiViewport* viewport,
                                 const UiTheme& theme) {
    const float right = viewport->WorkPos.x + viewport->WorkSize.x;
    const float bottom = viewport->WorkPos.y + viewport->WorkSize.y;
    for (int i = 0; i < 3; ++i) {
        const float offset = 4.0f + static_cast<float>(i) * 4.5f;
        draw_list->AddLine(
            ImVec2(right - offset - 2.0f, bottom - 2.0f),
            ImVec2(right - 2.0f, bottom - offset - 2.0f),
            theme.chassis.resize_grip_dark, 1.0f);
        draw_list->AddLine(
            ImVec2(right - offset - 1.0f, bottom - 2.0f),
            ImVec2(right - 2.0f, bottom - offset - 1.0f),
            theme.chassis.resize_grip_light, 1.0f);
    }
}

} // namespace

GuiApplication::GuiApplication(GuiAppOptions options)
    : options_(std::move(options)) {}

int GuiApplication::run() {
    // Disable X11 compositor bypass by default (improves desktop integration on KDE KWin and X11 compositors)
    SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        std::cerr << "Failed to initialize SDL: " << SDL_GetError() << '\n';
        return 1;
    }

    const char* glsl_version = "#version 130";
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

    const AppSettings startup_settings = load_app_settings(default_settings_path());

    SDL_WindowFlags window_flags = SDL_WINDOW_OPENGL |
                                   SDL_WINDOW_RESIZABLE |
                                   SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (startup_settings.borderless_window) {
        window_flags |= SDL_WINDOW_BORDERLESS;
    }
    const WindowLayoutGeometry startup_geom = compute_window_layout_geometry(startup_settings.layout_mode);
    SDL_Window* window = SDL_CreateWindow(
        "MyCDs", startup_geom.default_width, startup_geom.default_height, window_flags);
    if (!window) {
        std::cerr << "Failed to create SDL window: " << SDL_GetError() << '\n';
        SDL_Quit();
        return 1;
    }

    const char* video_driver = SDL_GetCurrentVideoDriver();
    BorderlessHitTestState hit_test_state{
        .is_wayland = (video_driver != nullptr && std::string_view(video_driver) == "wayland"),
        .allow_drag = false,
        .layout_mode = startup_settings.layout_mode,
    };
    apply_window_layout_geometry(window, startup_settings.layout_mode, hit_test_state, false);
    bool current_borderless = startup_settings.borderless_window;
    if (current_borderless) {
        SDL_SetWindowHitTest(window, borderless_hit_test, &hit_test_state);
    }

    SDL_GLContext gl_context = SDL_GL_CreateContext(window);
    if (!gl_context) {
        std::cerr << "Failed to create OpenGL context: " << SDL_GetError() << '\n';
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_GL_MakeCurrent(window, gl_context);
    SDL_GL_SetSwapInterval(1);
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    FontManager font_manager;
    font_manager.load_embedded_fonts(io);
    ImGui::StyleColorsDark();

    if (!ImGui_ImplSDL3_InitForOpenGL(window, gl_context)) {
        std::cerr << "Failed to initialize ImGui SDL3 backend\n";
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(gl_context);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    if (!ImGui_ImplOpenGL3_Init(glsl_version)) {
        std::cerr << "Failed to initialize ImGui OpenGL3 backend\n";
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(gl_context);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    if (!GetBrushedMetal().Initialize(CdBrushedMetal::kDefaultTileSizeWidth,
                                      CdBrushedMetal::kDefaultTileSizeHeight)) {
        std::cerr << "Warning: Failed to initialize brushed metal texture\n";
    }

    AppTheme current_theme = startup_settings.theme;
    AppFont current_font = startup_settings.font;
    AppFontSize current_font_size = startup_settings.font_size;
    LayoutMode current_layout_mode = startup_settings.layout_mode;
    SetActiveTheme(current_theme);
    font_manager.apply_font(io, current_font);
    font_manager.apply_font_size(current_font_size);

    mycds::PlaybackControllerConfig controller_config;
    controller_config.audioConfig.preferredDriver = options_.audio_driver;

    GuiSessionState session(controller_config);
    session.model.clear_disc();
    session.model.set_app_settings(startup_settings);
    session.load_persistent_state();
    session.model.set_active_eject_screen(session.persistent.last_eject_screen);

    const bool should_play = startup_settings.play_when_started && !options_.force_stopped;
    if (options_.cli_source_path.has_value()) {
        const bool is_dev = options_.cli_source_type_explicit
            ? options_.cli_source_is_device
            : (options_.cli_source_path->rfind("/dev/", 0) == 0);
        session.model.open_source_async(AsyncOpenRequest{
            .path = *options_.cli_source_path,
            .is_device = is_dev,
            .auto_play = should_play,
            .initial_track = options_.cli_track,
            .initial_seek_seconds = options_.cli_seek_seconds,
            .seek_is_disc_global = !options_.cli_track.has_value() && options_.cli_seek_seconds.has_value(),
        });
    } else if (!session.persistent.last_source_path.empty()) {
        std::optional<int> init_track = options_.cli_track.has_value()
            ? options_.cli_track
            : std::optional<int>(session.persistent.last_track);
        std::optional<double> init_seek = options_.cli_seek_seconds.has_value()
            ? options_.cli_seek_seconds
            : std::optional<double>(session.persistent.last_position_seconds);
        if (!options_.cli_track.has_value() && options_.cli_seek_seconds.has_value()) {
            init_track.reset();
        }
        session.model.open_source_async(AsyncOpenRequest{
            .path = session.persistent.last_source_path,
            .is_device = session.persistent.last_source_is_device,
            .auto_play = should_play,
            .initial_track = init_track,
            .initial_seek_seconds = init_seek,
            .seek_is_disc_global = !options_.cli_track.has_value() && options_.cli_seek_seconds.has_value(),
        });
    }

    auto sync_settings = [&]() {
        const AppSettings& s = session.model.app_settings();
        if (s.theme != current_theme) {
            current_theme = s.theme;
            SetActiveTheme(current_theme);
        }
        if (s.font != current_font) {
            current_font = s.font;
            font_manager.apply_font(io, current_font);
        }
        if (s.font_size != current_font_size) {
            current_font_size = s.font_size;
            font_manager.apply_font_size(current_font_size);
        }
        if (s.layout_mode != current_layout_mode) {
            current_layout_mode = s.layout_mode;
            apply_window_layout_geometry(window, current_layout_mode, hit_test_state, true);
        }
    };

    bool running = true;
    int current_swap_interval = 1;
    bool had_active_item_last_frame = false;
    bool borderless_drag_candidate = false;
    bool borderless_dragging = false;
    float drag_start_global_x = 0.0f;
    float drag_start_global_y = 0.0f;
    int drag_start_win_x = 0;
    int drag_start_win_y = 0;
    Uint64 last_user_activity_ticks = SDL_GetTicks();
    Uint64 last_persist_ticks = last_user_activity_ticks;
    constexpr Uint64 kInteractiveGracePeriodMs = 250;

    auto process_event = [&](const SDL_Event& ev) {
        ImGui_ImplSDL3_ProcessEvent(&ev);

        if (ev.type == SDL_EVENT_QUIT) {
            running = false;
        }
        if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
            ev.window.windowID == SDL_GetWindowID(window)) {
            running = false;
        }
        if ((ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || ev.type == SDL_EVENT_WINDOW_RESIZED) &&
            ev.window.windowID == SDL_GetWindowID(window)) {
            GetBrushedMetal().InvalidateCache();
        }

        sync_settings();

        if (ev.type == SDL_EVENT_KEY_DOWN) {
            if (ev.key.key == SDLK_F10 || ev.key.scancode == SDL_SCANCODE_F10) {
                running = false;
            }
            const bool ctrl_only =
                (ev.key.mod & SDL_KMOD_CTRL) != 0 &&
                (ev.key.mod & (SDL_KMOD_ALT | SDL_KMOD_GUI)) == 0;
            if (ctrl_only &&
                (ev.key.key == SDLK_Q || ev.key.key == 'Q' || ev.key.scancode == SDL_SCANCODE_Q)) {
                running = false;
            }
        }
    };

    while (running) {
        const Uint64 now_ticks = SDL_GetTicks();
        const bool user_recently_active = (now_ticks - last_user_activity_ticks < kInteractiveGracePeriodMs);
        const bool is_active_playback = session.model.is_playing() ||
                                        session.model.is_recording() ||
                                        session.model.is_loading_disc();

        SDL_Event event;
        bool had_events = false;

        if (!user_recently_active && !is_active_playback) {
            const double uptime = session.model.uptime_seconds();
            const double phase = std::fmod(uptime, 1.0);
            const double time_to_next_blink = (phase < 0.5) ? (0.5 - phase) : (1.0 - phase);
            int wait_ms = static_cast<int>(std::ceil(time_to_next_blink * 1000.0)) + 10;
            wait_ms = std::clamp(wait_ms, 10, 500);

            if (SDL_WaitEventTimeout(&event, wait_ms)) {
                had_events = true;
                process_event(event);
            }
        }

        while (SDL_PollEvent(&event)) {
            had_events = true;
            process_event(event);
        }

        if (had_events) {
            last_user_activity_ticks = SDL_GetTicks();
        }
        if (!running) {
            break;
        }
        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
            SDL_Delay(50);
            continue;
        }

        const bool is_interactive = had_events ||
                                    (SDL_GetTicks() - last_user_activity_ticks < kInteractiveGracePeriodMs) ||
                                    had_active_item_last_frame;
        const int desired_interval = is_interactive ? 1 : (is_active_playback ? 2 : 1);
        if (desired_interval != current_swap_interval) {
            SDL_GL_SetSwapInterval(desired_interval);
            current_swap_interval = desired_interval;
        }

        const bool desired_borderless = session.model.app_settings().borderless_window;
        if (desired_borderless != current_borderless) {
            current_borderless = desired_borderless;
            SDL_SetWindowBordered(window, !current_borderless);
            SDL_SetWindowHitTest(window,
                                 current_borderless ? borderless_hit_test : nullptr,
                                 current_borderless ? &hit_test_state : nullptr);
            if (!current_borderless) {
                borderless_drag_candidate = false;
                borderless_dragging = false;
            }
            GetBrushedMetal().InvalidateCache();
        }

        sync_settings();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        HandlePlayerShortcuts(session, io, running);
        session.model.update(static_cast<double>(io.DeltaTime));

        if (now_ticks - last_persist_ticks >= 5000) {
            last_persist_ticks = now_ticks;
            session.persist_playback_position();
        }

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGuiWindowFlags host_window_flags =
            ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoBringToFrontOnFocus |
            ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoScrollbar;
        if (!session.model.is_eject_menu_open()) {
            host_window_flags |= ImGuiWindowFlags_NoNavInputs;
        }

        ImGui::PushStyleVar(
            ImGuiStyleVar_WindowPadding,
            ImVec2(LayoutConstants::kWindowPaddingX, LayoutConstants::kWindowPaddingY));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

        ImGui::Begin("MyCDsMainWindow", nullptr, host_window_flags);

        const UiTheme& active_theme = GetActiveUiTheme();
        GetBrushedMetal().RenderBackground(
            ImGui::GetWindowDrawList(),
            viewport->WorkPos,
            viewport->WorkSize,
            active_theme
        );

        if (session.model.is_eject_menu_open()) {
            RenderEjectMenu(session, active_theme, ImGui::GetContentRegionAvail());
        } else {
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            const ImVec2 avail = ImGui::GetContentRegionAvail();
            const LayoutPlan plan = compute_layout_plan(
                origin.x, origin.y, avail.x, avail.y,
                session.model.app_settings(), ImGui::GetStyle().ItemSpacing.y);

            ImGui::SetCursorScreenPos(ImVec2(plan.display_rect.x, plan.display_rect.y));
            RenderCdDisplay(session.model, ImVec2(plan.display_rect.width, plan.display_rect.height));

            ImGui::SetCursorScreenPos(ImVec2(plan.meter_rect.x, plan.meter_rect.y));
            RenderCdVolumeMeter(session.model, ImVec2(plan.meter_rect.width, plan.meter_rect.height));

            ImGui::SetCursorScreenPos(ImVec2(plan.controls_rect.x, plan.controls_rect.y));
            RenderCdControls(session.model, ImVec2(plan.controls_rect.width, plan.controls_rect.height),
                             &session.prev_seek, &session.next_seek);

            if (plan.show_cover) {
                ImGui::SetCursorScreenPos(ImVec2(plan.cover_rect.x, plan.cover_rect.y));
                RenderCdCoverWidget(session.model, ImVec2(plan.cover_rect.width, plan.cover_rect.height));
            }
            if (plan.show_playlist) {
                ImGui::SetCursorScreenPos(ImVec2(plan.playlist_rect.x, plan.playlist_rect.y));
                RenderCdPlaylist(session.model, ImVec2(plan.playlist_rect.width, plan.playlist_rect.height),
                                 &session.playlist_dblclick_suppress_track);
            }
        }

        if (current_borderless && !(SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED)) {
            draw_borderless_resize_grip(ImGui::GetWindowDrawList(), viewport, active_theme);
        }

        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();

        const bool can_window_interact =
            current_borderless &&
            !ImGui::IsAnyItemHovered() &&
            !ImGui::IsAnyItemActive() &&
            !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
        hit_test_state.allow_drag = can_window_interact;

        if (current_borderless && !hit_test_state.is_wayland) {
            const ImVec2 mouse_pos = ImGui::GetMousePos();
            const int local_x = static_cast<int>(mouse_pos.x - viewport->WorkPos.x);
            const int local_y = static_cast<int>(mouse_pos.y - viewport->WorkPos.y);
            const bool in_resize_corner = is_in_bottom_right_resize_corner(window, local_x, local_y);
            const bool window_hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow);

            if (can_window_interact && window_hovered && !in_resize_corner &&
                ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                borderless_drag_candidate = false;
                borderless_dragging = false;
                if (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) {
                    SDL_RestoreWindow(window);
                } else {
                    SDL_MaximizeWindow(window);
                }
            } else {
                if (can_window_interact && window_hovered && !in_resize_corner &&
                    ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
                    !(SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED)) {
                    borderless_drag_candidate = true;
                    borderless_dragging = false;
                    SDL_GetGlobalMouseState(&drag_start_global_x, &drag_start_global_y);
                    SDL_GetWindowPosition(window, &drag_start_win_x, &drag_start_win_y);
                }

                if (borderless_drag_candidate) {
                    float gx = 0.0f;
                    float gy = 0.0f;
                    const SDL_MouseButtonFlags buttons = SDL_GetGlobalMouseState(&gx, &gy);
                    if ((buttons & SDL_BUTTON_LMASK) == 0) {
                        borderless_drag_candidate = false;
                        borderless_dragging = false;
                    } else {
                        const float dx = gx - drag_start_global_x;
                        const float dy = gy - drag_start_global_y;
                        if (!borderless_dragging && (dx * dx + dy * dy >= 9.0f)) {
                            borderless_dragging = true;
                        }
                        if (borderless_dragging) {
                            SDL_SetWindowPosition(
                                window,
                                drag_start_win_x + static_cast<int>(std::lround(dx)),
                                drag_start_win_y + static_cast<int>(std::lround(dy)));
                        }
                    }
                }
            }
        }

        had_active_item_last_frame = ImGui::IsAnyItemActive();

        ImGui::Render();
        int fb_width = 0;
        int fb_height = 0;
        SDL_GetWindowSizeInPixels(window, &fb_width, &fb_height);
        glViewport(0, 0, fb_width, fb_height);
        const ImVec4 clear_col = active_theme.chassis.window_clear_color;
        glClearColor(clear_col.x, clear_col.y, clear_col.z, clear_col.w);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }

    session.persist_playback_position();
    session.model.eject_disc();
    GetBrushedMetal().Shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    SDL_GL_DestroyContext(gl_context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

} // namespace mycds::gui
