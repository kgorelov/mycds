#include "gui/app/gui_application.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include "gui/app/font_manager.h"
#include "gui/app/input_shortcuts.h"
#include "gui/cd_layout.h"
#include "gui/engine/engine_registry.h"
#include "gui/engine/ui_engine.h"
#include "gui/state/gui_session_state.h"
#include "gui/theme/theme_loader.h"
#include "gui/theme/theme_registry.h"
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

namespace mycds::gui {

namespace {

constexpr int kBorderlessResizeCornerSize = 18;
constexpr float kWindowPaddingX = 24.0f;
constexpr float kWindowPaddingY = 20.0f;

struct BorderlessHitTestState {
    bool is_wayland{false};
    bool allow_drag{false};
    LayoutMode layout_mode{LayoutMode::Dynamic};
    float ui_scale{1.0f};
};

bool is_in_bottom_right_resize_corner(SDL_Window* window, int x, int y, float ui_scale) {
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) {
        return false;
    }
    int w = 0;
    int h = 0;
    SDL_GetWindowSize(window, &w, &h);
    const int corner_px = std::max(12, static_cast<int>(std::lround(kBorderlessResizeCornerSize * ui_scale)));
    return x >= (w - corner_px) &&
           y >= (h - corner_px);
}

SDL_HitTestResult SDLCALL borderless_hit_test(SDL_Window* win,
                                              const SDL_Point* area,
                                              void* data) {
    const auto* state = static_cast<const BorderlessHitTestState*>(data);
    const float ui_scale = state ? state->ui_scale : 1.0f;
    if (is_in_bottom_right_resize_corner(win, area->x, area->y, ui_scale)) {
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
                                  const IUiEngine& engine,
                                  LayoutMode layout_mode,
                                  float ui_scale,
                                  BorderlessHitTestState& hit_test_state,
                                  bool reset_to_default_size) {
    const float item_spacing_y = ImGui::GetCurrentContext() ? ImGui::GetStyle().ItemSpacing.y : 4.0f;
    const WindowLayoutGeometry geom = scale_window_layout_geometry(
        engine.compute_window_geometry(layout_mode, item_spacing_y), ui_scale);
    hit_test_state.layout_mode = layout_mode;
    hit_test_state.ui_scale = ui_scale;

    SDL_SetWindowMinimumSize(window, geom.min_width, geom.min_height);
    SDL_SetWindowMaximumSize(window, geom.max_width, geom.max_height);

    if (reset_to_default_size && layout_mode != LayoutMode::Dynamic) {
        SDL_SetWindowSize(window, geom.default_width, geom.default_height);
    }
}

void apply_wm_safe_window_scale(SDL_Window* window,
                                const IUiEngine& engine,
                                LayoutMode layout_mode,
                                float old_scale,
                                float new_scale,
                                BorderlessHitTestState& hit_test_state) {
    const float item_spacing_y = ImGui::GetCurrentContext() ? ImGui::GetStyle().ItemSpacing.y : 4.0f;
    const WindowLayoutGeometry geom = scale_window_layout_geometry(
        engine.compute_window_geometry(layout_mode, item_spacing_y), new_scale);
    hit_test_state.layout_mode = layout_mode;
    hit_test_state.ui_scale = new_scale;

    int cur_w = geom.default_width;
    int cur_h = geom.default_height;
    SDL_GetWindowSize(window, &cur_w, &cur_h);

    const float ratio = (old_scale > 0.0f) ? (new_scale / old_scale) : 1.0f;
    int target_w = std::max(geom.min_width, static_cast<int>(std::lround(static_cast<float>(cur_w) * ratio)));
    int target_h = std::max(geom.min_height, static_cast<int>(std::lround(static_cast<float>(cur_h) * ratio)));
    if (geom.max_width > 0) {
        target_w = std::min(target_w, geom.max_width);
    }
    if (geom.max_height > 0) {
        target_h = std::min(target_h, geom.max_height);
    }

    // Temporarily relax constraints so X11/Wayland allow shrinking below old min or growing above old locked max.
    SDL_SetWindowMinimumSize(window, 1, 1);
    SDL_SetWindowMaximumSize(window, 0, 0);

    const SDL_WindowFlags flags = SDL_GetWindowFlags(window);
    if ((flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)) == 0) {
        SDL_SetWindowSize(window, target_w, target_h);
    }

    SDL_SetWindowMinimumSize(window, geom.min_width, geom.min_height);
    SDL_SetWindowMaximumSize(window, geom.max_width, geom.max_height);
}

} // namespace

GuiApplication::GuiApplication(GuiAppOptions options)
    : options_(std::move(options)) {}

int GuiApplication::run() {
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
    std::unique_ptr<IUiEngine> active_engine =
        GetEngineRegistry().create_engine_or_default(startup_settings.ui_engine);
    if (!active_engine) {
        std::cerr << "Failed to create UI engine '" << startup_settings.ui_engine << "'\n";
        SDL_Quit();
        return 1;
    }

    SDL_WindowFlags window_flags = SDL_WINDOW_OPENGL |
                                   SDL_WINDOW_RESIZABLE |
                                   SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (startup_settings.borderless_window) {
        window_flags |= SDL_WINDOW_BORDERLESS;
    }
    int current_ui_scale_percent = normalize_ui_scale_percent(startup_settings.ui_scale_percent);
    float current_scale = ui_scale_factor(current_ui_scale_percent);

    const WindowLayoutGeometry startup_geom = scale_window_layout_geometry(
        active_engine->compute_window_geometry(startup_settings.layout_mode, 4.0f), current_scale);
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
        .ui_scale = current_scale,
    };
    apply_window_layout_geometry(window, *active_engine, startup_settings.layout_mode, current_scale, hit_test_state, false);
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

    if (!active_engine->initialize_gl_resources()) {
        std::cerr << "Warning: Failed to initialize UI engine GL resources\n";
    }

    {
        std::vector<std::string> theme_warnings;
        load_user_themes_into_registry(GetThemeRegistry(), default_themes_dir(), &theme_warnings);
        for (const std::string& warning : theme_warnings) {
            std::cerr << "Warning: Failed to load theme " << warning << '\n';
        }
    }

    std::string current_engine_id = std::string(active_engine->descriptor().id);
    std::string current_theme_id = startup_settings.theme_id;
    const UiTheme* active_theme = &GetThemeRegistry().get_theme_or_default(current_theme_id);
    std::uint64_t current_theme_revision = active_theme->revision;
    ApplyImGuiThemeColors(*active_theme);
    active_engine->on_theme_changed(*active_theme);

    AppFont current_font = startup_settings.font;
    AppFontSize current_font_size = startup_settings.font_size;
    LayoutMode current_layout_mode = startup_settings.layout_mode;
    font_manager.apply_font(io, current_font);
    font_manager.apply_font_size(current_font_size);

    mycds::PlaybackControllerConfig controller_config;
    controller_config.audioConfig.preferredDriver = options_.audio_driver;

    GuiSessionState session(controller_config);
    session.model.clear_disc();
    session.model.set_app_settings(startup_settings);
    session.load_configured_libraries_from_settings(startup_settings);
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
        if (s.ui_engine != current_engine_id) {
            if (auto next_engine = GetEngineRegistry().create_engine(s.ui_engine)) {
                active_engine->shutdown_gl_resources();
                active_engine = std::move(next_engine);
                current_engine_id = std::string(active_engine->descriptor().id);
                active_engine->initialize_gl_resources();
                active_engine->on_theme_changed(*active_theme);
                apply_window_layout_geometry(window, *active_engine, s.layout_mode, current_scale, hit_test_state, true);
            }
        }
        const UiTheme& resolved_theme = GetThemeRegistry().get_theme_or_default(s.theme_id);
        if (resolved_theme.id != current_theme_id || resolved_theme.revision != current_theme_revision) {
            active_theme = &resolved_theme;
            current_theme_id = resolved_theme.id;
            current_theme_revision = resolved_theme.revision;
            ApplyImGuiThemeColors(*active_theme);
            active_engine->on_theme_changed(*active_theme);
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
            apply_window_layout_geometry(window, *active_engine, current_layout_mode, current_scale, hit_test_state, true);
        }
        const int target_scale_percent = normalize_ui_scale_percent(s.ui_scale_percent);
        if (target_scale_percent != current_ui_scale_percent) {
            const float old_scale = current_scale;
            current_ui_scale_percent = target_scale_percent;
            current_scale = ui_scale_factor(current_ui_scale_percent);
            apply_wm_safe_window_scale(window, *active_engine, current_layout_mode, old_scale, current_scale, hit_test_state);
            int pw = 0;
            int ph = 0;
            SDL_GetWindowSizeInPixels(window, &pw, &ph);
            active_engine->on_window_resized(pw, ph);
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
        SDL_Event scaled_ev = ev;
        if (current_scale != 1.0f && scaled_ev.type == SDL_EVENT_MOUSE_MOTION) {
            scaled_ev.motion.x /= current_scale;
            scaled_ev.motion.y /= current_scale;
            scaled_ev.motion.xrel /= current_scale;
            scaled_ev.motion.yrel /= current_scale;
        }
        ImGui_ImplSDL3_ProcessEvent(&scaled_ev);

        if (ev.type == SDL_EVENT_QUIT) {
            running = false;
        }
        if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
            ev.window.windowID == SDL_GetWindowID(window)) {
            running = false;
        }
        if ((ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || ev.type == SDL_EVENT_WINDOW_RESIZED) &&
            ev.window.windowID == SDL_GetWindowID(window)) {
            int pw = 0;
            int ph = 0;
            SDL_GetWindowSizeInPixels(window, &pw, &ph);
            active_engine->on_window_resized(pw, ph);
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
                                        session.model.is_loading_disc() ||
                                        session.is_enrichment_active() ||
                                        session.model.cloud_status() == CloudStatus::Fetching;

        SDL_Event event;
        bool had_events = false;

        if (!user_recently_active && !is_active_playback) {
            const int wait_ms = active_engine->compute_idle_wait_timeout_ms(session);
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
            int pw = 0;
            int ph = 0;
            SDL_GetWindowSizeInPixels(window, &pw, &ph);
            active_engine->on_window_resized(pw, ph);
        }

        sync_settings();

        if (io.WantSetMousePos && current_scale != 1.0f) {
            io.MousePos.x *= current_scale;
            io.MousePos.y *= current_scale;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();

        if (current_scale != 1.0f) {
            if (SDL_GetMouseFocus() == nullptr &&
                SDL_GetKeyboardFocus() == window &&
                io.MousePos.x > -FLT_MAX * 0.5f &&
                io.MousePos.y > -FLT_MAX * 0.5f) {
                float global_x = 0.0f;
                float global_y = 0.0f;
                const SDL_MouseButtonFlags buttons = SDL_GetGlobalMouseState(&global_x, &global_y);
                if (buttons == 0) {
                    int wx = 0;
                    int wy = 0;
                    SDL_GetWindowPosition(window, &wx, &wy);
                    io.AddMousePosEvent(
                        (global_x - static_cast<float>(wx)) / current_scale,
                        (global_y - static_cast<float>(wy)) / current_scale);
                }
            }
            io.DisplaySize.x /= current_scale;
            io.DisplaySize.y /= current_scale;
            io.DisplayFramebufferScale.x *= current_scale;
            io.DisplayFramebufferScale.y *= current_scale;
        }

        ImGui::NewFrame();

        HandlePlayerShortcuts(session, io, running);
        session.poll_record_import();
        session.poll_background_enrichment();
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

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kWindowPaddingX, kWindowPaddingY));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

        ImGui::Begin("MyCDsMainWindow", nullptr, host_window_flags);

        const UiFrameContext frame_ctx{
            .theme = *active_theme,
            .viewport_pos = viewport->WorkPos,
            .viewport_size = viewport->WorkSize,
            .borderless_window = current_borderless,
            .window_maximized = (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0,
            .delta_time_seconds = static_cast<double>(io.DeltaTime),
        };
        active_engine->render(session, frame_ctx);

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
            const int local_x = static_cast<int>(std::lround((mouse_pos.x - viewport->WorkPos.x) * current_scale));
            const int local_y = static_cast<int>(std::lround((mouse_pos.y - viewport->WorkPos.y) * current_scale));
            const bool in_resize_corner = is_in_bottom_right_resize_corner(window, local_x, local_y, current_scale);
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
        const ImVec4 clear_col = active_theme->chassis.window_clear_color;
        glClearColor(clear_col.x, clear_col.y, clear_col.z, clear_col.w);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }

    session.persist_playback_position();
    session.model.eject_disc();
    active_engine->shutdown_gl_resources();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    SDL_GL_DestroyContext(gl_context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

} // namespace mycds::gui
