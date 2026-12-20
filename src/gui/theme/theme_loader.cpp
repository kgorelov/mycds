#include "gui/theme/theme_loader.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>

#include "gui/state/json_kv.h"

namespace mycds::gui {

namespace {

int hex_digit(char ch) noexcept {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

std::optional<int> parse_hex_byte(std::string_view s, std::size_t pos) noexcept {
    if (pos + 1 >= s.size()) return std::nullopt;
    const int hi = hex_digit(s[pos]);
    const int lo = hex_digit(s[pos + 1]);
    if (hi < 0 || lo < 0) return std::nullopt;
    return (hi << 4) | lo;
}

void read_color_u32(const JsonValue& obj, std::string_view key, ImU32& target) {
    if (const auto s = obj.get_string(key)) {
        if (const auto col = parse_hex_color_u32(*s)) {
            target = *col;
        }
    }
}

void read_color_vec4(const JsonValue& obj, std::string_view key, ImVec4& target) {
    if (const auto s = obj.get_string(key)) {
        if (const auto col = parse_hex_color_vec4(*s)) {
            target = *col;
        }
    }
}

void read_float(const JsonValue& obj, std::string_view key, float& target) {
    if (const auto v = obj.get_float(key)) {
        target = *v;
    }
}

void read_bool(const JsonValue& obj, std::string_view key, bool& target) {
    if (const auto v = obj.get_bool(key)) {
        target = *v;
    }
}

void read_bevel(const JsonValue& obj, std::string_view key, BevelColors& target) {
    const JsonValue* sub = obj.get_object(key);
    if (!sub) return;
    read_color_u32(*sub, "top", target.top);
    read_color_u32(*sub, "left", target.left);
    read_color_u32(*sub, "bottom", target.bottom);
    read_color_u32(*sub, "right", target.right);
}

void read_stateful(const JsonValue& obj, std::string_view key, StatefulColor& target) {
    const JsonValue* sub = obj.get_object(key);
    if (!sub) return;
    read_color_u32(*sub, "normal", target.normal);
    read_color_u32(*sub, "hovered", target.hovered);
    read_color_u32(*sub, "pressed", target.pressed);
    read_color_u32(*sub, "active", target.active);
    read_color_u32(*sub, "disabled", target.disabled);
}

void read_glow(const JsonValue& obj, std::string_view key, GlowColor& target) {
    const JsonValue* sub = obj.get_object(key);
    if (!sub) return;
    read_color_u32(*sub, "lit_core", target.lit_core);
    read_color_u32(*sub, "lit_glow", target.lit_glow);
    read_color_u32(*sub, "lit_highlight", target.lit_highlight);
    read_color_u32(*sub, "unlit", target.unlit);
}

void read_surface_material(const JsonValue& obj, std::string_view key, SurfaceMaterialParams& target) {
    const JsonValue* sub = obj.get_object(key);
    if (!sub) return;
    read_float(*sub, "base_luminance", target.base_luminance);
    read_float(*sub, "min_luminance", target.min_luminance);
    read_float(*sub, "max_luminance", target.max_luminance);
    read_float(*sub, "grain_contrast", target.grain_contrast);
    read_float(*sub, "tint_r", target.tint_r);
    read_float(*sub, "tint_g", target.tint_g);
    read_float(*sub, "tint_b", target.tint_b);
    read_color_u32(*sub, "fallback_fill", target.fallback_fill);
    read_color_u32(*sub, "ambient_top", target.ambient_top);
    read_color_u32(*sub, "ambient_bottom", target.ambient_bottom);
}

void apply_chassis(const JsonValue& obj, ChassisTokens& c) {
    read_surface_material(obj, "metal", c.metal);
    read_color_vec4(obj, "window_clear_color", c.window_clear_color);
    read_bevel(obj, "outer_chamfer", c.outer_chamfer);
    read_color_u32(obj, "outer_chamfer_secondary", c.outer_chamfer_secondary);
    read_color_u32(obj, "outer_bottom_contact", c.outer_bottom_contact);
    read_color_u32(obj, "panel_recess_tint", c.panel_recess_tint);
    read_color_u32(obj, "panel_bezel", c.panel_bezel);
    read_color_u32(obj, "panel_top_highlight", c.panel_top_highlight);
    read_color_u32(obj, "silkscreen_label", c.silkscreen_label);
    read_color_u32(obj, "divider_shadow", c.divider_shadow);
    read_color_u32(obj, "divider_highlight", c.divider_highlight);
    read_color_u32(obj, "resize_grip_dark", c.resize_grip_dark);
    read_color_u32(obj, "resize_grip_light", c.resize_grip_light);
    read_color_u32(obj, "bolt_well_fill", c.bolt_well_fill);
    read_color_u32(obj, "bolt_well_ring", c.bolt_well_ring);
    read_color_u32(obj, "bolt_head_fill", c.bolt_head_fill);
    read_color_u32(obj, "bolt_head_outer_ring", c.bolt_head_outer_ring);
    read_color_u32(obj, "bolt_head_inner_ring", c.bolt_head_inner_ring);
    read_color_u32(obj, "bolt_specular_arc", c.bolt_specular_arc);
    read_color_u32(obj, "bolt_shadow_arc", c.bolt_shadow_arc);
    read_color_u32(obj, "bolt_hex_fill", c.bolt_hex_fill);
    read_color_u32(obj, "bolt_hex_outline", c.bolt_hex_outline);
    read_color_u32(obj, "bolt_hex_highlight", c.bolt_hex_highlight);
    read_color_u32(obj, "screw_fill", c.screw_fill);
    read_color_u32(obj, "screw_ring", c.screw_ring);
    read_color_u32(obj, "screw_slot", c.screw_slot);
}

void apply_controls(const JsonValue& obj, ControlTokens& c) {
    read_color_u32(obj, "socket_bg", c.socket_bg);
    read_color_u32(obj, "socket_inner_shadow", c.socket_inner_shadow);
    read_color_u32(obj, "socket_bezel_light", c.socket_bezel_light);
    read_stateful(obj, "button_face", c.button_face);
    read_bevel(obj, "bevel_raised", c.bevel_raised);
    read_bevel(obj, "bevel_depressed", c.bevel_depressed);
    read_stateful(obj, "icon_accent", c.icon_accent);
    read_stateful(obj, "button_label", c.button_label);
    read_color_u32(obj, "label_etched_shadow", c.label_etched_shadow);
    read_color_u32(obj, "icon_drop_shadow", c.icon_drop_shadow);
    read_color_u32(obj, "bloom_outer_bright", c.bloom_outer_bright);
    read_color_u32(obj, "bloom_outer_dim", c.bloom_outer_dim);
    read_color_u32(obj, "bloom_mid_bright", c.bloom_mid_bright);
    read_color_u32(obj, "bloom_mid_dim", c.bloom_mid_dim);
    read_color_u32(obj, "bloom_inner_bright", c.bloom_inner_bright);
    read_color_u32(obj, "bloom_inner_dim", c.bloom_inner_dim);
    read_color_u32(obj, "mini_led_well", c.mini_led_well);
    read_color_u32(obj, "mini_led_off", c.mini_led_off);
    read_stateful(obj, "record_lens", c.record_lens);
    read_glow(obj, "record_bloom", c.record_bloom);
    read_color_u32(obj, "record_bezel_ring", c.record_bezel_ring);
    read_color_u32(obj, "knob_drop_shadow", c.knob_drop_shadow);
    read_stateful(obj, "knob_face", c.knob_face);
    read_color_u32(obj, "knob_knurl_light", c.knob_knurl_light);
    read_color_u32(obj, "knob_knurl_dark", c.knob_knurl_dark);
    read_color_u32(obj, "knob_groove_outer", c.knob_groove_outer);
    read_color_u32(obj, "knob_groove_mid", c.knob_groove_mid);
    read_color_u32(obj, "knob_groove_inner", c.knob_groove_inner);
    read_color_u32(obj, "knob_cap_fill", c.knob_cap_fill);
    read_color_u32(obj, "knob_cap_border", c.knob_cap_border);
    read_color_u32(obj, "knob_cap_highlight", c.knob_cap_highlight);
    read_color_u32(obj, "knob_tick_unlit", c.knob_tick_unlit);
    read_color_u32(obj, "knob_title_text", c.knob_title_text);
    read_stateful(obj, "knob_value_text", c.knob_value_text);
}

void apply_display(const JsonValue& obj, DisplayTokens& d) {
    read_color_u32(obj, "glass_bg", d.glass_bg);
    read_color_u32(obj, "glass_bezel", d.glass_bezel);
    read_color_u32(obj, "glass_bottom_highlight", d.glass_bottom_highlight);
    read_color_u32(obj, "glass_glare_top_left", d.glass_glare_top_left);
    read_color_u32(obj, "glass_glare_top_right", d.glass_glare_top_right);
    read_glow(obj, "primary_segment", d.primary_segment);
    read_glow(obj, "record_segment", d.record_segment);
    read_color_u32(obj, "header_text", d.header_text);
    read_color_u32(obj, "muted_text", d.muted_text);
    read_color_u32(obj, "divider_line_top", d.divider_line_top);
    read_color_u32(obj, "divider_line_bottom", d.divider_line_bottom);
    read_color_u32(obj, "tile_bg", d.tile_bg);
    read_color_u32(obj, "tile_border_unlit", d.tile_border_unlit);
    read_color_u32(obj, "tile_border_ok", d.tile_border_ok);
    read_color_u32(obj, "tile_border_error", d.tile_border_error);
    read_color_u32(obj, "tile_hover_ok", d.tile_hover_ok);
    read_color_u32(obj, "tile_hover_error", d.tile_hover_error);
    read_glow(obj, "status_ok", d.status_ok);
    read_glow(obj, "status_error", d.status_error);
    read_color_u32(obj, "progress_glow_outer", d.progress_glow_outer);
    read_color_u32(obj, "progress_glow_inner", d.progress_glow_inner);
    read_color_u32(obj, "progress_hover_fill", d.progress_hover_fill);
    read_color_u32(obj, "progress_hover_outline", d.progress_hover_outline);
    read_glow(obj, "vu_green", d.vu_green);
    read_glow(obj, "vu_yellow", d.vu_yellow);
    read_glow(obj, "vu_red", d.vu_red);
    read_color_u32(obj, "vu_led_well", d.vu_led_well);
    read_color_u32(obj, "vu_led_unlit_border", d.vu_led_unlit_border);
    read_color_u32(obj, "vu_scale_tick_normal", d.vu_scale_tick_normal);
    read_color_u32(obj, "vu_scale_text_normal", d.vu_scale_text_normal);
    read_color_u32(obj, "vu_scale_tick_warn", d.vu_scale_tick_warn);
    read_color_u32(obj, "vu_scale_text_warn", d.vu_scale_text_warn);
    read_color_u32(obj, "vu_scale_tick_clip", d.vu_scale_tick_clip);
    read_color_u32(obj, "vu_scale_text_clip", d.vu_scale_text_clip);
    read_color_u32(obj, "vu_badge_bg", d.vu_badge_bg);
    read_color_u32(obj, "vu_badge_border", d.vu_badge_border);
    read_color_u32(obj, "vu_peak_active_border", d.vu_peak_active_border);
    read_color_u32(obj, "vu_peak_active_text", d.vu_peak_active_text);
    read_color_u32(obj, "vu_peak_unlit_bg", d.vu_peak_unlit_bg);
    read_color_u32(obj, "vu_peak_unlit_border", d.vu_peak_unlit_border);
    read_color_u32(obj, "vu_peak_unlit_text", d.vu_peak_unlit_text);
    read_color_u32(obj, "playlist_active_bg", d.playlist_active_bg);
    read_color_u32(obj, "playlist_active_border", d.playlist_active_border);
    read_color_u32(obj, "playlist_hover_bg", d.playlist_hover_bg);
    read_color_vec4(obj, "scrollbar_bg", d.scrollbar_bg);
    read_color_vec4(obj, "scrollbar_grab", d.scrollbar_grab);
    read_color_vec4(obj, "scrollbar_grab_hovered", d.scrollbar_grab_hovered);
    read_color_vec4(obj, "scrollbar_grab_active", d.scrollbar_grab_active);
}

void apply_content(const JsonValue& obj, ContentTokens& c) {
    read_color_vec4(obj, "panel_child_bg", c.panel_child_bg);
    read_color_vec4(obj, "text_primary", c.text_primary);
    read_color_vec4(obj, "text_secondary", c.text_secondary);
    read_color_vec4(obj, "text_disabled", c.text_disabled);
    read_color_vec4(obj, "text_section_header", c.text_section_header);
    read_color_vec4(obj, "text_accent", c.text_accent);
    read_color_vec4(obj, "text_success", c.text_success);
    read_color_vec4(obj, "text_warning", c.text_warning);
    read_color_vec4(obj, "text_error", c.text_error);
    read_color_u32(obj, "search_match_highlight", c.search_match_highlight);
    read_color_vec4(obj, "input_bg", c.input_bg);
    read_color_vec4(obj, "input_bg_hovered", c.input_bg_hovered);
    read_color_vec4(obj, "input_bg_active", c.input_bg_active);
    read_color_vec4(obj, "input_border", c.input_border);
    read_stateful(obj, "card_bg", c.card_bg);
    read_stateful(obj, "card_border", c.card_border);
    read_color_u32(obj, "card_title", c.card_title);
    read_color_u32(obj, "card_subtitle", c.card_subtitle);
    read_color_u32(obj, "card_meta", c.card_meta);
    read_color_u32(obj, "cover_bg", c.cover_bg);
    read_color_u32(obj, "cover_border", c.cover_border);
    read_color_u32(obj, "jewel_spine_bg", c.jewel_spine_bg);
    read_color_u32(obj, "jewel_spine_line", c.jewel_spine_line);
    read_stateful(obj, "disc_fill", c.disc_fill);
    read_stateful(obj, "disc_rim", c.disc_rim);
    read_color_u32(obj, "disc_ring_mid", c.disc_ring_mid);
    read_color_u32(obj, "disc_ring_inner", c.disc_ring_inner);
    read_color_u32(obj, "disc_sheen", c.disc_sheen);
    read_color_u32(obj, "disc_empty_fill", c.disc_empty_fill);
    read_color_u32(obj, "disc_empty_rim", c.disc_empty_rim);
    read_color_u32(obj, "drive_slot_bg", c.drive_slot_bg);
    read_color_u32(obj, "drive_eject_fill", c.drive_eject_fill);
    read_color_u32(obj, "drive_eject_border", c.drive_eject_border);
    read_color_u32(obj, "folder_fill", c.folder_fill);
    read_stateful(obj, "folder_rim", c.folder_rim);
    read_color_u32(obj, "parent_folder_fill", c.parent_folder_fill);
    read_stateful(obj, "parent_folder_rim", c.parent_folder_rim);
    read_color_u32(obj, "file_doc_fill", c.file_doc_fill);
    read_stateful(obj, "file_doc_rim", c.file_doc_rim);
    read_color_u32(obj, "file_doc_lines", c.file_doc_lines);
}

void apply_imgui(const JsonValue& obj, ImGuiBaseColors& i) {
    read_bool(obj, "use_light_preset", i.use_light_preset);
    read_color_vec4(obj, "text", i.text);
    read_color_vec4(obj, "text_disabled", i.text_disabled);
    read_color_vec4(obj, "popup_bg", i.popup_bg);
    read_color_vec4(obj, "border", i.border);
    read_color_vec4(obj, "frame_bg", i.frame_bg);
    read_color_vec4(obj, "frame_bg_hovered", i.frame_bg_hovered);
    read_color_vec4(obj, "frame_bg_active", i.frame_bg_active);
    read_color_vec4(obj, "check_mark", i.check_mark);
    read_color_vec4(obj, "button", i.button);
    read_color_vec4(obj, "button_hovered", i.button_hovered);
    read_color_vec4(obj, "button_active", i.button_active);
    read_color_vec4(obj, "header", i.header);
    read_color_vec4(obj, "header_hovered", i.header_hovered);
    read_color_vec4(obj, "header_active", i.header_active);
}

UiTheme resolve_base_theme(std::string_view base_id, const ThemeRegistry* base_registry) {
    if (base_registry) {
        if (const UiTheme* found = base_registry->find_theme(base_id)) {
            return *found;
        }
    }
    if (base_id == "light") return MakeLightTheme();
    if (base_id == "champagne_amber") return MakeChampagneAmberTheme();
    if (base_id == "phosphor_green") return MakePhosphorGreenTheme();
    return MakeDarkTheme();
}

} // namespace

std::optional<ImU32> parse_hex_color_u32(std::string_view hex) noexcept {
    if (hex.empty() || hex[0] != '#') {
        return std::nullopt;
    }
    if (hex.size() != 7 && hex.size() != 9) {
        return std::nullopt;
    }
    const auto r = parse_hex_byte(hex, 1);
    const auto g = parse_hex_byte(hex, 3);
    const auto b = parse_hex_byte(hex, 5);
    const auto a = (hex.size() == 9) ? parse_hex_byte(hex, 7) : std::optional<int>(255);
    if (!r || !g || !b || !a) {
        return std::nullopt;
    }
    return IM_COL32(*r, *g, *b, *a);
}

std::optional<ImVec4> parse_hex_color_vec4(std::string_view hex) noexcept {
    const auto col = parse_hex_color_u32(hex);
    if (!col) {
        return std::nullopt;
    }
    return ImVec4(
        static_cast<float>((*col >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f,
        static_cast<float>((*col >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f,
        static_cast<float>((*col >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f,
        static_cast<float>((*col >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f);
}

std::optional<UiTheme> load_theme_from_json_string(
    std::string_view json_text,
    const ThemeRegistry* base_registry,
    std::string* error_out) {
    const auto parsed = parse_json(json_text, error_out);
    if (!parsed.has_value()) {
        return std::nullopt;
    }
    if (!parsed->is_object()) {
        if (error_out) {
            *error_out = "Theme root must be a JSON object";
        }
        return std::nullopt;
    }

    const std::string_view base_id = parsed->get_string("base").value_or("dark");
    UiTheme theme = resolve_base_theme(base_id, base_registry);

    if (const auto id = parsed->get_string("id"); id && !id->empty()) {
        theme.id = std::string(*id);
    } else {
        if (error_out) {
            *error_out = "Theme JSON missing non-empty \"id\" field";
        }
        return std::nullopt;
    }

    if (const auto name = parsed->get_string("name"); name && !name->empty()) {
        theme.display_name = std::string(*name);
    } else {
        theme.display_name = theme.id;
    }
    theme.revision = 1;

    if (const JsonValue* chassis = parsed->get_object("chassis")) {
        apply_chassis(*chassis, theme.chassis);
    }
    if (const JsonValue* controls = parsed->get_object("controls")) {
        apply_controls(*controls, theme.controls);
    }
    if (const JsonValue* display = parsed->get_object("display")) {
        apply_display(*display, theme.display);
    }
    if (const JsonValue* content = parsed->get_object("content")) {
        apply_content(*content, theme.content);
    }
    if (const JsonValue* imgui = parsed->get_object("imgui")) {
        apply_imgui(*imgui, theme.imgui);
    }

    return theme;
}

std::optional<UiTheme> load_theme_from_file(
    const std::filesystem::path& path,
    const ThemeRegistry* base_registry,
    std::string* error_out) {
    std::ifstream in(path);
    if (!in.is_open()) {
        if (error_out) {
            *error_out = "Cannot open theme file: " + path.string();
        }
        return std::nullopt;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return load_theme_from_json_string(ss.str(), base_registry, error_out);
}

std::filesystem::path default_themes_dir() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && xdg[0] != '\0') {
        return std::filesystem::path(xdg) / "mycds" / "themes";
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        return std::filesystem::path(home) / ".config" / "mycds" / "themes";
    }
    return std::filesystem::path("themes");
}

std::size_t load_user_themes_into_registry(
    ThemeRegistry& registry,
    const std::filesystem::path& themes_dir,
    std::vector<std::string>* warnings) {
    std::error_code ec;
    if (themes_dir.empty() || !std::filesystem::exists(themes_dir, ec) ||
        !std::filesystem::is_directory(themes_dir, ec)) {
        return 0;
    }

    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(
             themes_dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec) break;
        std::error_code file_ec;
        if (entry.is_regular_file(file_ec) && entry.path().extension() == ".json") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());

    std::size_t loaded_count = 0;
    for (const auto& file : files) {
        std::string err;
        if (auto theme = load_theme_from_file(file, &registry, &err)) {
            registry.register_theme(std::move(*theme));
            ++loaded_count;
        } else if (warnings) {
            warnings->push_back(file.filename().string() + ": " + err);
        }
    }
    return loaded_count;
}

} // namespace mycds::gui
