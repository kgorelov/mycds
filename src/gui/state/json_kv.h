#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mycds::gui {

/// Minimal, dependency-free JSON value representation for settings and themes.
struct JsonValue {
    enum class Type {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object,
    };

    using Object = std::map<std::string, JsonValue, std::less<>>;
    using Array = std::vector<JsonValue>;

    Type type{Type::Null};
    bool bool_val{false};
    double number_val{0.0};
    std::string string_val{};
    Array array_val{};
    Object object_val{};

    [[nodiscard]] bool is_null() const noexcept { return type == Type::Null; }
    [[nodiscard]] bool is_bool() const noexcept { return type == Type::Bool; }
    [[nodiscard]] bool is_number() const noexcept { return type == Type::Number; }
    [[nodiscard]] bool is_string() const noexcept { return type == Type::String; }
    [[nodiscard]] bool is_array() const noexcept { return type == Type::Array; }
    [[nodiscard]] bool is_object() const noexcept { return type == Type::Object; }

    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept {
        if (!is_object()) {
            return nullptr;
        }
        const auto it = object_val.find(key);
        return (it != object_val.end()) ? &it->second : nullptr;
    }

    [[nodiscard]] std::optional<bool> get_bool(std::string_view key) const noexcept {
        if (const JsonValue* v = find(key); v && v->is_bool()) {
            return v->bool_val;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<double> get_number(std::string_view key) const noexcept {
        if (const JsonValue* v = find(key); v && v->is_number()) {
            return v->number_val;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<float> get_float(std::string_view key) const noexcept {
        if (const auto n = get_number(key)) {
            return static_cast<float>(*n);
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<std::string_view> get_string(std::string_view key) const noexcept {
        if (const JsonValue* v = find(key); v && v->is_string()) {
            return std::string_view(v->string_val);
        }
        return std::nullopt;
    }

    [[nodiscard]] const JsonValue* get_object(std::string_view key) const noexcept {
        if (const JsonValue* v = find(key); v && v->is_object()) {
            return v;
        }
        return nullptr;
    }
};

/// Parses a JSON document string into a JsonValue.
/// Returns std::nullopt on syntax error and populates `error_out` if provided.
[[nodiscard]] std::optional<JsonValue> parse_json(std::string_view input,
                                                  std::string* error_out = nullptr);

/// Escapes a raw string for safe embedding inside JSON double quotes.
[[nodiscard]] std::string escape_json_string(std::string_view input);

/// Serializes a JsonValue to a pretty-printed JSON string.
[[nodiscard]] std::string serialize_json(const JsonValue& value, int indent_spaces = 2);

/// Helper builder for flat/nested JSON objects.
class JsonObjectWriter {
public:
    void set_bool(std::string key, bool value);
    void set_number(std::string key, double value);
    void set_int(std::string key, std::int64_t value);
    void set_string(std::string key, std::string value);

    [[nodiscard]] std::string to_string(int indent_spaces = 2) const;

private:
    struct Entry {
        std::string key;
        JsonValue value;
    };
    std::vector<Entry> entries_{};
};

} // namespace mycds::gui
