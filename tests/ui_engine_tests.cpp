#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>

#include "gui/cd_layout.h"
#include "gui/eject_menu_state.h"
#include "gui/engine/engine_registry.h"
#include "gui/engine/hifi/hifi_rack_engine.h"
#include "gui/engine/ui_engine.h"
#include "gui/state/gui_session_state.h"
#include "gui/theme/theme_registry.h"
#include "imgui.h"

using namespace mycds::gui;

namespace {

class MockUiEngine final : public IUiEngine {
public:
    UiEngineDescriptor descriptor() const noexcept override {
        return UiEngineDescriptor{
            .id = "mock_engine",
            .display_name = "Mock Engine",
            .description = "Headless test engine",
        };
    }

    bool initialize_gl_resources() override { return true; }
    void shutdown_gl_resources() noexcept override {}
    void on_window_resized(int, int) override {}
    void on_theme_changed(const UiTheme& theme) override { last_theme_id = theme.id; }

    WindowLayoutGeometry compute_window_geometry(LayoutMode, float) const override {
        return WindowLayoutGeometry{640, 200, 480, 140, 0, 0};
    }

    int compute_idle_wait_timeout_ms(const GuiSessionState&) const noexcept override {
        return 250;
    }

    void render(GuiSessionState& state, const UiFrameContext& frame) override {
        ++render_calls;
        last_theme_id = frame.theme.id;
        last_album = state.model.album_title();
    }

    int render_calls{0};
    std::string last_theme_id{};
    std::string last_album{};
};

class UiEngineTest : public ::testing::Test {
protected:
    void SetUp() override {
        imgui_ctx_ = ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(1504.0f, 720.0f);
        io.DeltaTime = 1.0f / 60.0f;

        unsigned char* pixels = nullptr;
        int w = 0;
        int h = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
    }

    void TearDown() override {
        if (imgui_ctx_) {
            ImGui::DestroyContext(imgui_ctx_);
            imgui_ctx_ = nullptr;
        }
    }

    ImGuiContext* imgui_ctx_{nullptr};
};

} // namespace

TEST_F(UiEngineTest, EngineRegistryDiscoversAndCreatesHiFiRackEngine) {
    EngineRegistry registry;
    ASSERT_FALSE(registry.descriptors().empty());
    ASSERT_NE(registry.find_descriptor("hifi_rack"), nullptr);
    EXPECT_EQ(registry.find_descriptor("does_not_exist"), nullptr);

    auto engine = registry.create_engine_or_default("does_not_exist");
    ASSERT_NE(engine, nullptr);
    EXPECT_EQ(engine->descriptor().id, "hifi_rack");

    const WindowLayoutGeometry geom = engine->compute_window_geometry(LayoutMode::Dynamic, 4.0f);
    EXPECT_GT(geom.min_width, 0);
    EXPECT_GT(geom.min_height, 0);
}

TEST_F(UiEngineTest, HiFiRackEngineRendersAllThemesLayoutsAndScreensHeadless) {
    HiFiRackEngine engine;
    GuiSessionState session;
    ThemeRegistry themes;

    const LayoutMode modes[] = {LayoutMode::Dynamic, LayoutMode::Horizontal, LayoutMode::Vertical};
    const EjectMenuScreen screens[] = {
        EjectMenuScreen::Cd,
        EjectMenuScreen::ImageFile,
        EjectMenuScreen::Library,
        EjectMenuScreen::DiskInfo,
        EjectMenuScreen::Settings,
        EjectMenuScreen::About,
    };

    for (const UiTheme& theme : themes.themes()) {
        engine.on_theme_changed(theme);
        EXPECT_FALSE(engine.brushed_metal().IsCacheValid());

        for (LayoutMode mode : modes) {
            AppSettings s = session.model.app_settings();
            s.layout_mode = mode;
            session.model.set_app_settings(s);
            session.model.close_eject_menu();

            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0, 0));
            ImGui::SetNextWindowSize(ImVec2(1504, 720));
            ImGui::Begin("EngineTestMain", nullptr, ImGuiWindowFlags_NoDecoration);

            engine.render(session, UiFrameContext{
                .theme = theme,
                .viewport_pos = ImVec2(0, 0),
                .viewport_size = ImVec2(1504, 720),
                .borderless_window = true,
                .window_maximized = false,
                .delta_time_seconds = 1.0 / 60.0,
            });

            EXPECT_GT(ImGui::GetWindowDrawList()->VtxBuffer.size(), 0);
            ImGui::End();
            ImGui::Render();
        }

        session.model.open_eject_menu();
        for (EjectMenuScreen screen : screens) {
            session.model.set_active_eject_screen(screen);
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0, 0));
            ImGui::SetNextWindowSize(ImVec2(1504, 720));
            ImGui::Begin("EngineTestMenu", nullptr, ImGuiWindowFlags_NoDecoration);

            engine.render(session, UiFrameContext{
                .theme = theme,
                .viewport_pos = ImVec2(0, 0),
                .viewport_size = ImVec2(1504, 720),
                .borderless_window = false,
                .window_maximized = false,
                .delta_time_seconds = 1.0 / 60.0,
            });

            EXPECT_GT(ImGui::GetWindowDrawList()->VtxBuffer.size(), 0);
            ImGui::End();
            ImGui::Render();
        }
    }
}

TEST_F(UiEngineTest, SwitchingEnginesPreservesGuiSessionState) {
    GuiSessionState session;
    session.model.load_disc("Pink Floyd", "Animals", {{1, 400, "Pigs on the Wing"}});
    session.model.set_volume(0.42);
    session.model.open_eject_menu();
    session.model.set_active_eject_screen(EjectMenuScreen::Library);
    session.library_screen.catalog.set_search_query("animals");

    const UiTheme dark = MakeDarkTheme();
    const UiTheme light = MakeLightTheme();

    std::unique_ptr<IUiEngine> engine = std::make_unique<HiFiRackEngine>();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(1504, 720));
    ImGui::Begin("SwapTest1", nullptr, ImGuiWindowFlags_NoDecoration);
    engine->render(session, UiFrameContext{.theme = dark, .viewport_pos = ImVec2(0, 0), .viewport_size = ImVec2(1504, 720)});
    ImGui::End();
    ImGui::Render();

    auto mock = std::make_unique<MockUiEngine>();
    MockUiEngine* mock_ptr = mock.get();
    engine->shutdown_gl_resources();
    engine = std::move(mock);
    engine->on_theme_changed(light);

    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(640, 200));
    ImGui::Begin("SwapTest2", nullptr, ImGuiWindowFlags_NoDecoration);
    engine->render(session, UiFrameContext{.theme = light, .viewport_pos = ImVec2(0, 0), .viewport_size = ImVec2(640, 200)});
    ImGui::End();
    ImGui::Render();

    EXPECT_EQ(mock_ptr->render_calls, 1);
    EXPECT_EQ(mock_ptr->last_theme_id, "light");
    EXPECT_EQ(mock_ptr->last_album, "Animals");
    EXPECT_NEAR(session.model.volume(), 0.42, 0.001);
    EXPECT_EQ(session.model.active_eject_screen(), EjectMenuScreen::Library);
    EXPECT_EQ(session.library_screen.catalog.search_query(), "animals");
}

TEST(UiEngineSettingsTests, EngineAndThemeIdPersistenceAndLegacyMigration) {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "mycds_engine_settings_test" / "settings.json";
    std::error_code ec;
    std::filesystem::remove_all(path.parent_path(), ec);

    // 1. Round-trip new fields
    AppSettings saved;
    saved.ui_engine = "mock_engine";
    saved.theme_id = "custom_champagne";
    EXPECT_TRUE(save_app_settings(path, saved));

    const AppSettings loaded = load_app_settings(path);
    EXPECT_EQ(loaded.ui_engine, "mock_engine");
    EXPECT_EQ(loaded.theme_id, "custom_champagne");

    // 2. Legacy settings.json without ui_engine
    {
        std::ofstream out(path, std::ios::trunc);
        out << "{\n  \"theme\": \"light\"\n}\n";
    }
    const AppSettings migrated = load_app_settings(path);
    EXPECT_EQ(migrated.ui_engine, "hifi_rack");
    EXPECT_EQ(migrated.theme_id, "light");
    EXPECT_EQ(migrated.theme, AppTheme::Light);

    std::filesystem::remove_all(path.parent_path(), ec);
}

TEST(UiScaleGeometryTests, ScalesDynamicHorizontalAndVerticalConstraints) {
    // Base logical geometry at 100% with ItemSpacing.y = 4.0f:
    // min_w = 728, min_h = 504
    const WindowLayoutGeometry dyn = compute_window_layout_geometry(LayoutMode::Dynamic, 4.0f);
    const WindowLayoutGeometry horiz = compute_window_layout_geometry(LayoutMode::Horizontal, 4.0f);
    const WindowLayoutGeometry vert = compute_window_layout_geometry(LayoutMode::Vertical, 4.0f);

    // 100% identity
    const WindowLayoutGeometry dyn_100 = scale_window_layout_geometry(dyn, ui_scale_factor(100));
    EXPECT_EQ(dyn_100.min_width, 728);
    EXPECT_EQ(dyn_100.min_height, 504);
    EXPECT_EQ(dyn_100.default_width, 1504);
    EXPECT_EQ(dyn_100.default_height, 504);
    EXPECT_EQ(dyn_100.max_width, 0);
    EXPECT_EQ(dyn_100.max_height, 0);

    // 80% scale
    const WindowLayoutGeometry dyn_80 = scale_window_layout_geometry(dyn, ui_scale_factor(80));
    EXPECT_EQ(dyn_80.min_width, 583);
    EXPECT_EQ(dyn_80.min_height, 404);
    EXPECT_EQ(dyn_80.default_width, 1203);
    EXPECT_EQ(dyn_80.default_height, 404);
    EXPECT_EQ(dyn_80.max_width, 0);
    EXPECT_EQ(dyn_80.max_height, 0);

    const WindowLayoutGeometry horiz_80 = scale_window_layout_geometry(horiz, ui_scale_factor(80));
    EXPECT_EQ(horiz_80.min_width, 583);
    EXPECT_EQ(horiz_80.min_height, 404);
    EXPECT_EQ(horiz_80.default_width, 1203);
    EXPECT_EQ(horiz_80.default_height, 404);
    EXPECT_EQ(horiz_80.max_width, LayoutConstants::kUnconstrainedMaxSize);
    EXPECT_EQ(horiz_80.max_height, horiz_80.min_height);

    const WindowLayoutGeometry vert_80 = scale_window_layout_geometry(vert, ui_scale_factor(80));
    EXPECT_EQ(vert_80.min_width, 583);
    EXPECT_EQ(vert_80.min_height, 404);
    EXPECT_EQ(vert_80.default_width, 583);
    EXPECT_EQ(vert_80.default_height, 784);
    EXPECT_EQ(vert_80.max_width, vert_80.min_width);
    EXPECT_EQ(vert_80.max_height, LayoutConstants::kUnconstrainedMaxSize);

    // 120% scale (verifies ceil for min and exact min == max lock)
    const WindowLayoutGeometry horiz_120 = scale_window_layout_geometry(horiz, ui_scale_factor(120));
    EXPECT_EQ(horiz_120.min_width, 874);
    EXPECT_EQ(horiz_120.min_height, 605);
    EXPECT_EQ(horiz_120.default_width, 1805);
    EXPECT_EQ(horiz_120.default_height, 605);
    EXPECT_EQ(horiz_120.max_width, LayoutConstants::kUnconstrainedMaxSize);
    EXPECT_EQ(horiz_120.max_height, horiz_120.min_height);

    const WindowLayoutGeometry vert_120 = scale_window_layout_geometry(vert, ui_scale_factor(120));
    EXPECT_EQ(vert_120.min_width, 874);
    EXPECT_EQ(vert_120.min_height, 605);
    EXPECT_EQ(vert_120.default_width, 874);
    EXPECT_EQ(vert_120.default_height, 1176);
    EXPECT_EQ(vert_120.max_width, vert_120.min_width);
    EXPECT_EQ(vert_120.max_height, LayoutConstants::kUnconstrainedMaxSize);
}

TEST_F(UiEngineTest, HiFiRackEngineRendersAcrossUiScalesHeadless) {
    HiFiRackEngine engine;
    GuiSessionState session;
    const UiTheme theme = MakeDarkTheme();
    ImGuiIO& io = ImGui::GetIO();

    for (int scale_percent = kMinUiScalePercent; scale_percent <= kMaxUiScalePercent; scale_percent += kUiScaleStepPercent) {
        const float scale = ui_scale_factor(scale_percent);
        io.DisplaySize = ImVec2(1504.0f, 720.0f);
        io.DisplayFramebufferScale = ImVec2(scale, scale);

        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("ScaleRenderTest", nullptr, ImGuiWindowFlags_NoDecoration);

        engine.render(session, UiFrameContext{
            .theme = theme,
            .viewport_pos = ImVec2(0, 0),
            .viewport_size = io.DisplaySize,
            .borderless_window = true,
            .window_maximized = false,
            .delta_time_seconds = 1.0 / 60.0,
        });

        EXPECT_GT(ImGui::GetWindowDrawList()->VtxBuffer.size(), 0)
            << "Failed at scale " << scale_percent << "%";
        ImGui::End();
        ImGui::Render();
    }

    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
}
