#pragma once

#include "library/library_types.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mycds::library {

/// Minimal RFC 8259 JSON value preserving exact 64-bit signed/unsigned integers.
struct JsonValue {
    enum class Type {
        Null,
        Bool,
        Int,
        UInt,
        Double,
        String,
        Array,
        Object
    };

    using Array = std::vector<JsonValue>;
    using Object = std::map<std::string, JsonValue, std::less<>>;

    Type type{Type::Null};
    bool bool_val{false};
    std::int64_t int_val{0};
    std::uint64_t uint_val{0};
    double double_val{0.0};
    std::string string_val{};
    Array array_val{};
    Object object_val{};

    static JsonValue make_null() { return JsonValue{}; }
    static JsonValue make_bool(bool v) {
        JsonValue j;
        j.type = Type::Bool;
        j.bool_val = v;
        return j;
    }
    static JsonValue make_int(std::int64_t v) {
        JsonValue j;
        j.type = Type::Int;
        j.int_val = v;
        return j;
    }
    static JsonValue make_uint(std::uint64_t v) {
        JsonValue j;
        j.type = Type::UInt;
        j.uint_val = v;
        return j;
    }
    static JsonValue make_double(double v) {
        JsonValue j;
        j.type = Type::Double;
        j.double_val = v;
        return j;
    }
    static JsonValue make_string(std::string v) {
        JsonValue j;
        j.type = Type::String;
        j.string_val = std::move(v);
        return j;
    }
    static JsonValue make_array(Array v = {}) {
        JsonValue j;
        j.type = Type::Array;
        j.array_val = std::move(v);
        return j;
    }
    static JsonValue make_object(Object v = {}) {
        JsonValue j;
        j.type = Type::Object;
        j.object_val = std::move(v);
        return j;
    }

    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept {
        if (type != Type::Object) {
            return nullptr;
        }
        const auto it = object_val.find(key);
        return (it != object_val.end()) ? &it->second : nullptr;
    }

    [[nodiscard]] std::optional<bool> get_bool(std::string_view key) const noexcept {
        if (const JsonValue* v = find(key); v && v->type == Type::Bool) {
            return v->bool_val;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<std::int64_t> get_int(std::string_view key) const noexcept;
    [[nodiscard]] std::optional<std::uint64_t> get_uint(std::string_view key) const noexcept;

    [[nodiscard]] std::optional<std::string_view> get_string(std::string_view key) const noexcept {
        if (const JsonValue* v = find(key); v && v->type == Type::String) {
            return std::string_view(v->string_val);
        }
        return std::nullopt;
    }

    [[nodiscard]] const JsonValue* get_object(std::string_view key) const noexcept {
        if (const JsonValue* v = find(key); v && v->type == Type::Object) {
            return v;
        }
        return nullptr;
    }

    [[nodiscard]] const JsonValue* get_array(std::string_view key) const noexcept {
        if (const JsonValue* v = find(key); v && v->type == Type::Array) {
            return v;
        }
        return nullptr;
    }
};

[[nodiscard]] std::optional<JsonValue> parse_json(
    std::string_view input,
    std::string* error_out = nullptr);

[[nodiscard]] std::string escape_json_string(std::string_view input);

[[nodiscard]] std::string serialize_json(const JsonValue& value, int indent_spaces = 2);

// Enum string conversions (shared across JSON serialization & future backends).
[[nodiscard]] const char* to_string(LibraryType type) noexcept;
[[nodiscard]] std::optional<LibraryType> parse_library_type(std::string_view s) noexcept;

[[nodiscard]] const char* to_string(DiscKind kind) noexcept;
[[nodiscard]] std::optional<DiscKind> parse_disc_kind(std::string_view s) noexcept;

[[nodiscard]] const char* to_string(DescriptorFormat fmt) noexcept;
[[nodiscard]] std::optional<DescriptorFormat> parse_descriptor_format(std::string_view s) noexcept;

[[nodiscard]] const char* to_string(AudioEncoding enc) noexcept;
[[nodiscard]] std::optional<AudioEncoding> parse_audio_encoding(std::string_view s) noexcept;

[[nodiscard]] const char* to_string(ArtworkRole role) noexcept;
[[nodiscard]] std::optional<ArtworkRole> parse_artwork_role(std::string_view s) noexcept;

[[nodiscard]] const char* to_string(ArtworkVariant variant) noexcept;
[[nodiscard]] std::optional<ArtworkVariant> parse_artwork_variant(std::string_view s) noexcept;

// Domain JSON conversions.
[[nodiscard]] JsonValue to_json(const LibraryInfo& info);
[[nodiscard]] LibraryInfo library_info_from_json(const JsonValue& root);

[[nodiscard]] JsonValue to_json(const DiscRecord& record);
[[nodiscard]] DiscRecord disc_record_from_json(const JsonValue& root);

[[nodiscard]] JsonValue to_json(const DiscSummary& summary);
[[nodiscard]] DiscSummary disc_summary_from_json(const JsonValue& root);

[[nodiscard]] JsonValue to_json(const PlaylistSummary& summary);
[[nodiscard]] PlaylistSummary playlist_summary_from_json(const JsonValue& root);

[[nodiscard]] JsonValue to_json(const Playlist& playlist);
[[nodiscard]] Playlist playlist_from_json(const JsonValue& root);

// Current UTC timestamp in ISO-8601 format ("YYYY-MM-DDTHH:MM:SSZ").
[[nodiscard]] std::string current_utc_iso8601();

// Atomic write: writes `<path>.tmp.<pid>`, fsyncs, renames into place, and cleans up on error.
void atomic_write_bytes(
    const std::filesystem::path& path,
    std::span<const std::byte> data);

void atomic_write_file(
    const std::filesystem::path& path,
    std::string_view content);

} // namespace mycds::library
