#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "gui/cd_brushed_metal.h"
#include "gui/state/json_kv.h"
#include "gui/theme/theme_loader.h"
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

TEST(UiThemeTests, ShowcaseThemesRegisteredAndDistinct) {
    ThemeRegistry registry;
    const UiTheme* champagne = registry.find_theme("champagne_amber");
    const UiTheme* phosphor = registry.find_theme("phosphor_green");
    ASSERT_NE(champagne, nullptr);
    ASSERT_NE(phosphor, nullptr);
    EXPECT_TRUE(champagne->imgui.use_light_preset);
    EXPECT_FALSE(phosphor->imgui.use_light_preset);
    EXPECT_NE(champagne->display.primary_segment.lit_core, MakeLightTheme().display.primary_segment.lit_core);
    EXPECT_NE(phosphor->display.primary_segment.lit_core, MakeDarkTheme().display.primary_segment.lit_core);
}

TEST(UiThemeTests, HexColorParsingValidAndInvalid) {
    const auto rgb = parse_hex_color_u32("#102030");
    ASSERT_TRUE(rgb.has_value());
    EXPECT_EQ(*rgb, IM_COL32(0x10, 0x20, 0x30, 0xFF));

    const auto rgba = parse_hex_color_u32("#aAbBcC80");
    ASSERT_TRUE(rgba.has_value());
    EXPECT_EQ(*rgba, IM_COL32(0xAA, 0xBB, 0xCC, 0x80));

    const auto vec = parse_hex_color_vec4("#FF0080FF");
    ASSERT_TRUE(vec.has_value());
    EXPECT_FLOAT_EQ(vec->x, 1.0f);
    EXPECT_FLOAT_EQ(vec->y, 0.0f);
    EXPECT_NEAR(vec->z, 128.0f / 255.0f, 1e-4f);
    EXPECT_FLOAT_EQ(vec->w, 1.0f);

    EXPECT_FALSE(parse_hex_color_u32("102030").has_value());
    EXPECT_FALSE(parse_hex_color_u32("#12345").has_value());
    EXPECT_FALSE(parse_hex_color_u32("#1234567").has_value());
    EXPECT_FALSE(parse_hex_color_u32("#GGGGGG").has_value());
}

TEST(UiThemeTests, JsonKvRoundTripAndMalformedInput) {
    JsonObjectWriter writer;
    writer.set_string("name", "Hello \"World\"\nLine2");
    writer.set_bool("enabled", true);
    writer.set_int("count", 42);
    writer.set_number("ratio", 3.5);
    const std::string json = writer.to_string();

    std::string err;
    const auto parsed = parse_json(json, &err);
    ASSERT_TRUE(parsed.has_value()) << err;
    EXPECT_EQ(parsed->get_string("name"), "Hello \"World\"\nLine2");
    EXPECT_EQ(parsed->get_bool("enabled"), true);
    EXPECT_EQ(parsed->get_number("count"), 42.0);
    EXPECT_EQ(parsed->get_number("ratio"), 3.5);

    std::string bad_err;
    EXPECT_FALSE(parse_json("{ \"unterminated\": ", &bad_err).has_value());
    EXPECT_FALSE(bad_err.empty());
}

TEST(UiThemeTests, JsonThemePartialOverrideInheritsBaseAndIgnoresInvalidHex) {
    constexpr const char* kThemeJson = R"({
        "id": "warm_champagne",
        "name": "Vintage Champagne & Amber",
        "base": "light",
        "chassis": {
            "metal": {
                "base_luminance": 205.0,
                "tint_r": 1.03
            }
        },
        "display": {
            "glass_bg": "#100C08",
            "header_text": "#NOTHEX",
            "primary_segment": {
                "lit_core": "#FFB418FF",
                "lit_glow": "#FF82004B"
            }
        }
    })";

    const UiTheme light = MakeLightTheme();
    std::string err;
    const auto loaded = load_theme_from_json_string(kThemeJson, nullptr, &err);
    ASSERT_TRUE(loaded.has_value()) << err;

    EXPECT_EQ(loaded->id, "warm_champagne");
    EXPECT_EQ(loaded->display_name, "Vintage Champagne & Amber");
    EXPECT_FLOAT_EQ(loaded->chassis.metal.base_luminance, 205.0f);
    EXPECT_FLOAT_EQ(loaded->chassis.metal.tint_r, 1.03f);
    // Inherited fields from light base
    EXPECT_FLOAT_EQ(loaded->chassis.metal.tint_g, light.chassis.metal.tint_g);
    EXPECT_EQ(loaded->display.header_text, light.display.header_text); // invalid hex fell back
    // Overridden hex colors
    EXPECT_EQ(loaded->display.glass_bg, IM_COL32(0x10, 0x0C, 0x08, 0xFF));
    EXPECT_EQ(loaded->display.primary_segment.lit_core, IM_COL32(0xFF, 0xB4, 0x18, 0xFF));
    EXPECT_EQ(loaded->display.primary_segment.lit_glow, IM_COL32(0xFF, 0x82, 0x00, 0x4B));
    EXPECT_EQ(loaded->display.primary_segment.unlit, light.display.primary_segment.unlit);

    // Missing id should fail cleanly
    EXPECT_FALSE(load_theme_from_json_string(R"({"name": "No ID"})", nullptr, &err).has_value());
    // Malformed JSON should fail cleanly
    EXPECT_FALSE(load_theme_from_json_string("{bad json", nullptr, &err).has_value());
}

TEST(UiThemeTests, LoadUserThemesFromDirectorySkipsMalformedFiles) {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "mycds_theme_loader_test";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);

    {
        std::ofstream good(dir / "01_good.json");
        good << R"({"id": "user_ocean", "name": "Ocean", "base": "dark", "display": {"glass_bg": "#04101AFF"}})";
    }
    {
        std::ofstream bad(dir / "02_bad.json");
        bad << "{ this is not valid json";
    }
    {
        std::ofstream ignored(dir / "notes.txt");
        ignored << "not a theme";
    }

    ThemeRegistry registry;
    const std::size_t initial_count = registry.themes().size();
    std::vector<std::string> warnings;
    const std::size_t loaded_count = load_user_themes_into_registry(registry, dir, &warnings);

    EXPECT_EQ(loaded_count, 1u);
    EXPECT_EQ(registry.themes().size(), initial_count + 1u);
    EXPECT_EQ(warnings.size(), 1u);

    const UiTheme* ocean = registry.find_theme("user_ocean");
    ASSERT_NE(ocean, nullptr);
    EXPECT_EQ(ocean->display_name, "Ocean");
    EXPECT_EQ(ocean->display.glass_bg, IM_COL32(0x04, 0x10, 0x1A, 0xFF));

    std::filesystem::remove_all(dir, ec);
}
