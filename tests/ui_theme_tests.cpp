#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>

#include "gui/cd_brushed_metal.h"
#include "gui/theme/theme_registry.h"
#include "gui/theme/ui_theme.h"
#include "imgui.h"

using namespace mycds::gui;

namespace {

float RelativeLuminanceFromU32(ImU32 col) {
    const float r = static_cast<float>((col >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f;
    const float g = static_cast<float>((col >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f;
    const float b = static_cast<float>((col >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f;
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

float RelativeLuminanceFromVec4(const ImVec4& col) {
    return 0.2126f * col.x + 0.7152f * col.y + 0.0722f * col.z;
}

uint8_t AlphaFromU32(ImU32 col) {
    return static_cast<uint8_t>((col >> IM_COL32_A_SHIFT) & 0xFF);
}

} // namespace

TEST(UiThemeTests, StatefulColorResolvePrecedenceAllCombinations) {
    const StatefulColor sc{
        .normal = IM_COL32(10, 10, 10, 255),
        .hovered = IM_COL32(20, 20, 20, 255),
        .pressed = IM_COL32(30, 30, 30, 255),
        .active = IM_COL32(40, 40, 40, 255),
        .disabled = IM_COL32(50, 50, 50, 255),
    };

    for (int mask = 0; mask < 16; ++mask) {
        const WidgetState s{
            .enabled = (mask & 0x1) != 0,
            .hovered = (mask & 0x2) != 0,
            .pressed = (mask & 0x4) != 0,
            .active = (mask & 0x8) != 0,
        };

        ImU32 expected = sc.normal;
        if (!s.enabled) {
            expected = sc.disabled;
        } else if (s.pressed) {
            expected = sc.pressed;
        } else if (s.active) {
            expected = sc.active;
        } else if (s.hovered) {
            expected = sc.hovered;
        }

        EXPECT_EQ(sc.resolve(s), expected)
            << "Failed for mask=" << mask;
    }
}

TEST(UiThemeTests, BuiltInThemesPresentAndComplete) {
    ThemeRegistry registry;
    ASSERT_GE(registry.themes().size(), 2u);

    const UiTheme* dark = registry.find_theme("dark");
    const UiTheme* light = registry.find_theme("light");
    ASSERT_NE(dark, nullptr);
    ASSERT_NE(light, nullptr);

    EXPECT_EQ(registry.find_theme("nonexistent"), nullptr);
    EXPECT_EQ(registry.get_theme_or_default("nonexistent").id, "dark");

    for (const UiTheme& t : registry.themes()) {
        EXPECT_FALSE(t.id.empty());
        EXPECT_FALSE(t.display_name.empty());
        EXPECT_GE(t.revision, 1u);

        // Verify essential foreground/surface tokens have non-zero alpha
        EXPECT_GT(AlphaFromU32(t.controls.socket_bg), 0u);
        EXPECT_GT(AlphaFromU32(t.controls.button_face.normal), 0u);
        EXPECT_GT(AlphaFromU32(t.controls.button_label.normal), 0u);
        EXPECT_GT(AlphaFromU32(t.display.glass_bg), 0u);
        EXPECT_GT(AlphaFromU32(t.display.primary_segment.lit_core), 0u);
        EXPECT_GT(AlphaFromU32(t.display.status_ok.lit_core), 0u);
        EXPECT_GT(AlphaFromU32(t.display.status_error.lit_core), 0u);
        EXPECT_GT(t.content.panel_child_bg.w, 0.0f);
        EXPECT_GT(t.content.text_primary.w, 0.0f);
        EXPECT_GT(t.content.input_bg.w, 0.0f);
        EXPECT_GT(t.content.input_border.w, 0.0f);
        EXPECT_GT(t.chassis.window_clear_color.w, 0.0f);

        // Contrast checks: primary text vs panel child bg
        const float text_vs_panel = std::abs(
            RelativeLuminanceFromVec4(t.content.text_primary) -
            RelativeLuminanceFromVec4(t.content.panel_child_bg));
        EXPECT_GT(text_vs_panel, 0.45f) << "Low text/panel contrast in theme: " << t.id;

        // Contrast check: button label vs button face
        const float btn_label_vs_face = std::abs(
            RelativeLuminanceFromU32(t.controls.button_label.normal) -
            RelativeLuminanceFromU32(t.controls.button_face.normal));
        EXPECT_GT(btn_label_vs_face, 0.30f) << "Low button label/face contrast in theme: " << t.id;

        // Contrast check: lit 7-segment digits vs smoked glass
        const float seg_vs_glass = std::abs(
            RelativeLuminanceFromU32(t.display.primary_segment.lit_core) -
            RelativeLuminanceFromU32(t.display.glass_bg));
        EXPECT_GT(seg_vs_glass, 0.45f) << "Low segment/glass contrast in theme: " << t.id;

        // Contrast check: input background matches theme polarity
        const float input_vs_text = std::abs(
            RelativeLuminanceFromVec4(t.content.text_primary) -
            RelativeLuminanceFromVec4(t.content.input_bg));
        EXPECT_GT(input_vs_text, 0.45f) << "Low text/input contrast in theme: " << t.id;
    }
}

TEST(UiThemeTests, RegisterThemeReplacesAndIncrementsRevision) {
    ThemeRegistry registry;
    UiTheme custom = MakeDarkTheme();
    custom.id = "custom_test";
    custom.display_name = "Custom Test";
    custom.revision = 1;

    registry.register_theme(custom);
    const UiTheme* first = registry.find_theme("custom_test");
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(first->revision, 1u);

    custom.display_name = "Custom Test Updated";
    registry.register_theme(custom);
    const UiTheme* second = registry.find_theme("custom_test");
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(second->display_name, "Custom Test Updated");
    EXPECT_EQ(second->revision, 2u);
}

TEST(UiThemeTests, ApplyImGuiThemeColorsUpdatesStyle) {
    ImGuiContext* ctx = ImGui::CreateContext();
    const UiTheme light = MakeLightTheme();
    ApplyImGuiThemeColors(light);
    EXPECT_FLOAT_EQ(ImGui::GetStyle().Colors[ImGuiCol_Text].x, light.imgui.text.x);
    EXPECT_FLOAT_EQ(ImGui::GetStyle().Colors[ImGuiCol_FrameBg].x, light.imgui.frame_bg.x);

    const UiTheme dark = MakeDarkTheme();
    ApplyImGuiThemeColors(dark);
    EXPECT_FLOAT_EQ(ImGui::GetStyle().Colors[ImGuiCol_Text].x, dark.imgui.text.x);
    EXPECT_FLOAT_EQ(ImGui::GetStyle().Colors[ImGuiCol_FrameBg].x, dark.imgui.frame_bg.x);

    ImGui::DestroyContext(ctx);
}

TEST(UiThemeTests, BrushedMetalGeneratesDistinctPixelsFromMaterialParams) {
    const UiTheme dark = MakeDarkTheme();
    const UiTheme light = MakeLightTheme();

    const auto dark_px = CdBrushedMetal::GeneratePixels(64, 32, dark.chassis.metal, 0x12345678);
    const auto light_px = CdBrushedMetal::GeneratePixels(64, 32, light.chassis.metal, 0x12345678);

    ASSERT_EQ(dark_px.size(), 64u * 32u);
    ASSERT_EQ(light_px.size(), 64u * 32u);

    double dark_mean = 0.0;
    double light_mean = 0.0;
    for (size_t i = 0; i < dark_px.size(); ++i) {
        dark_mean += dark_px[i].g;
        light_mean += light_px[i].g;
    }
    dark_mean /= static_cast<double>(dark_px.size());
    light_mean /= static_cast<double>(light_px.size());

    EXPECT_LT(dark_mean, 60.0);
    EXPECT_GT(light_mean, 170.0);
}
