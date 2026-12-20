#include "gui/state/json_kv.h"

#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace mycds::gui {

namespace {

constexpr int kMaxParseDepth = 64;

class JsonParser {
public:
    explicit JsonParser(std::string_view input) : input_(input) {}

    std::optional<JsonValue> parse(std::string* error_out) {
        skip_ws();
        auto val = parse_value(0);
        if (!val.has_value()) {
            if (error_out) {
                *error_out = error_;
            }
            return std::nullopt;
        }
        skip_ws();
        if (pos_ != input_.size()) {
            error_ = "Unexpected trailing characters at offset " + std::to_string(pos_);
            if (error_out) {
                *error_out = error_;
            }
            return std::nullopt;
        }
        return val;
    }

private:
    void skip_ws() noexcept {
        while (pos_ < input_.size() &&
               std::isspace(static_cast<unsigned char>(input_[pos_]))) {
            ++pos_;
        }
    }

    bool fail(std::string msg) {
        if (error_.empty()) {
            error_ = std::move(msg) + " at offset " + std::to_string(pos_);
        }
        return false;
    }

    std::optional<JsonValue> parse_value(int depth) {
        if (depth > kMaxParseDepth) {
            fail("Maximum nesting depth exceeded");
            return std::nullopt;
        }
        skip_ws();
        if (pos_ >= input_.size()) {
            fail("Unexpected end of input");
            return std::nullopt;
        }

        const char ch = input_[pos_];
        if (ch == '{') return parse_object(depth + 1);
        if (ch == '[') return parse_array(depth + 1);
        if (ch == '"') {
            auto s = parse_string();
            if (!s.has_value()) return std::nullopt;
            JsonValue v;
            v.type = JsonValue::Type::String;
            v.string_val = std::move(*s);
            return v;
        }
        if (ch == 't') return parse_literal("true", JsonValue{JsonValue::Type::Bool, true});
        if (ch == 'f') return parse_literal("false", JsonValue{JsonValue::Type::Bool, false});
        if (ch == 'n') return parse_literal("null", JsonValue{JsonValue::Type::Null});
        if (ch == '-' || std::isdigit(static_cast<unsigned char>(ch))) {
            return parse_number();
        }

        fail(std::string("Unexpected character '") + ch + "'");
        return std::nullopt;
    }

    std::optional<JsonValue> parse_literal(std::string_view lit, JsonValue out) {
        if (input_.substr(pos_, lit.size()) != lit) {
            fail(std::string("Expected '") + std::string(lit) + "'");
            return std::nullopt;
        }
        pos_ += lit.size();
        return out;
    }

    std::optional<std::string> parse_string() {
        if (pos_ >= input_.size() || input_[pos_] != '"') {
            fail("Expected '\"'");
            return std::nullopt;
        }
        ++pos_;
        std::string result;
        while (pos_ < input_.size()) {
            const char ch = input_[pos_++];
            if (ch == '"') {
                return result;
            }
            if (static_cast<unsigned char>(ch) < 0x20) {
                fail("Unescaped control character in string");
                return std::nullopt;
            }
            if (ch == '\\') {
                if (pos_ >= input_.size()) {
                    fail("Incomplete escape sequence");
                    return std::nullopt;
                }
                const char esc = input_[pos_++];
                switch (esc) {
                    case '"':  result.push_back('"'); break;
                    case '\\': result.push_back('\\'); break;
                    case '/':  result.push_back('/'); break;
                    case 'b':  result.push_back('\b'); break;
                    case 'f':  result.push_back('\f'); break;
                    case 'n':  result.push_back('\n'); break;
                    case 'r':  result.push_back('\r'); break;
                    case 't':  result.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > input_.size()) {
                            fail("Incomplete \\u escape sequence");
                            return std::nullopt;
                        }
                        std::uint32_t cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            const char h = input_[pos_++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= static_cast<std::uint32_t>(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= static_cast<std::uint32_t>(10 + (h - 'a'));
                            else if (h >= 'A' && h <= 'F') cp |= static_cast<std::uint32_t>(10 + (h - 'A'));
                            else {
                                fail("Invalid hex digit in \\u escape");
                                return std::nullopt;
                            }
                        }
                        if (cp <= 0x7F) {
                            result.push_back(static_cast<char>(cp));
                        } else if (cp <= 0x7FF) {
                            result.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
                            result.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            result.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
                            result.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            result.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default:
                        fail(std::string("Invalid escape '\\") + esc + "'");
                        return std::nullopt;
                }
            } else {
                result.push_back(ch);
            }
        }
        fail("Unterminated string");
        return std::nullopt;
    }

    std::optional<JsonValue> parse_number() {
        const std::size_t start = pos_;
        if (input_[pos_] == '-') {
            ++pos_;
        }
        if (pos_ >= input_.size()) {
            fail("Invalid number");
            return std::nullopt;
        }
        if (input_[pos_] == '0') {
            ++pos_;
        } else if (std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
            while (pos_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
                ++pos_;
            }
        } else {
            fail("Invalid number");
            return std::nullopt;
        }
        if (pos_ < input_.size() && input_[pos_] == '.') {
            ++pos_;
            if (pos_ >= input_.size() || !std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
                fail("Invalid fractional part in number");
                return std::nullopt;
            }
            while (pos_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
                ++pos_;
            }
        }
        if (pos_ < input_.size() && (input_[pos_] == 'e' || input_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < input_.size() && (input_[pos_] == '+' || input_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= input_.size() || !std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
                fail("Invalid exponent in number");
                return std::nullopt;
            }
            while (pos_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
                ++pos_;
            }
        }
        try {
            const std::string token(input_.substr(start, pos_ - start));
            const double val = std::stod(token);
            JsonValue out;
            out.type = JsonValue::Type::Number;
            out.number_val = val;
            return out;
        } catch (...) {
            fail("Number out of range");
            return std::nullopt;
        }
    }

    std::optional<JsonValue> parse_array(int depth) {
        ++pos_; // consume '['
        JsonValue arr;
        arr.type = JsonValue::Type::Array;
        skip_ws();
        if (pos_ < input_.size() && input_[pos_] == ']') {
            ++pos_;
            return arr;
        }
        while (true) {
            auto elem = parse_value(depth);
            if (!elem.has_value()) {
                return std::nullopt;
            }
            arr.array_val.push_back(std::move(*elem));
            skip_ws();
            if (pos_ >= input_.size()) {
                fail("Unterminated array");
                return std::nullopt;
            }
            if (input_[pos_] == ']') {
                ++pos_;
                return arr;
            }
            if (input_[pos_] != ',') {
                fail("Expected ',' or ']' in array");
                return std::nullopt;
            }
            ++pos_;
        }
    }

    std::optional<JsonValue> parse_object(int depth) {
        ++pos_; // consume '{'
        JsonValue obj;
        obj.type = JsonValue::Type::Object;
        skip_ws();
        if (pos_ < input_.size() && input_[pos_] == '}') {
            ++pos_;
            return obj;
        }
        while (true) {
            skip_ws();
            if (pos_ >= input_.size() || input_[pos_] != '"') {
                fail("Expected object key string");
                return std::nullopt;
            }
            auto key = parse_string();
            if (!key.has_value()) {
                return std::nullopt;
            }
            skip_ws();
            if (pos_ >= input_.size() || input_[pos_] != ':') {
                fail("Expected ':' after object key");
                return std::nullopt;
            }
            ++pos_;
            auto val = parse_value(depth);
            if (!val.has_value()) {
                return std::nullopt;
            }
            obj.object_val[std::move(*key)] = std::move(*val);
            skip_ws();
            if (pos_ >= input_.size()) {
                fail("Unterminated object");
                return std::nullopt;
            }
            if (input_[pos_] == '}') {
                ++pos_;
                return obj;
            }
            if (input_[pos_] != ',') {
                fail("Expected ',' or '}' in object");
                return std::nullopt;
            }
            ++pos_;
        }
    }

    std::string_view input_;
    std::size_t pos_{0};
    std::string error_{};
};

void write_indent(std::ostringstream& out, int level, int indent_spaces) {
    for (int i = 0; i < level * indent_spaces; ++i) {
        out.put(' ');
    }
}

void write_number(std::ostringstream& out, double value) {
    if (!std::isfinite(value)) {
        out << "null";
        return;
    }
    const double rounded = std::round(value);
    if (value == rounded && std::abs(value) < 9.0e15) {
        out << static_cast<std::int64_t>(rounded);
        return;
    }
    out << std::setprecision(12) << value;
}

void write_value(std::ostringstream& out, const JsonValue& val, int level, int indent_spaces) {
    switch (val.type) {
        case JsonValue::Type::Null:
            out << "null";
            break;
        case JsonValue::Type::Bool:
            out << (val.bool_val ? "true" : "false");
            break;
        case JsonValue::Type::Number:
            write_number(out, val.number_val);
            break;
        case JsonValue::Type::String:
            out << '"' << escape_json_string(val.string_val) << '"';
            break;
        case JsonValue::Type::Array: {
            if (val.array_val.empty()) {
                out << "[]";
                break;
            }
            out << "[\n";
            for (std::size_t i = 0; i < val.array_val.size(); ++i) {
                write_indent(out, level + 1, indent_spaces);
                write_value(out, val.array_val[i], level + 1, indent_spaces);
                if (i + 1 < val.array_val.size()) out << ',';
                out << '\n';
            }
            write_indent(out, level, indent_spaces);
            out << ']';
            break;
        }
        case JsonValue::Type::Object: {
            if (val.object_val.empty()) {
                out << "{}";
                break;
            }
            out << "{\n";
            std::size_t idx = 0;
            for (const auto& [k, v] : val.object_val) {
                write_indent(out, level + 1, indent_spaces);
                out << '"' << escape_json_string(k) << "\": ";
                write_value(out, v, level + 1, indent_spaces);
                if (++idx < val.object_val.size()) out << ',';
                out << '\n';
            }
            write_indent(out, level, indent_spaces);
            out << '}';
            break;
        }
    }
}

} // namespace

std::optional<JsonValue> parse_json(std::string_view input, std::string* error_out) {
    JsonParser parser(input);
    return parser.parse(error_out);
}

std::string escape_json_string(std::string_view input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (char ch : input) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(ch) < 0x20) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(kHex[(static_cast<unsigned char>(ch) >> 4) & 0x0F]);
                    out.push_back(kHex[static_cast<unsigned char>(ch) & 0x0F]);
                } else {
                    out.push_back(ch);
                }
                break;
        }
    }
    return out;
}

std::string serialize_json(const JsonValue& value, int indent_spaces) {
    std::ostringstream out;
    write_value(out, value, 0, indent_spaces);
    out << '\n';
    return out.str();
}

void JsonObjectWriter::set_bool(std::string key, bool value) {
    JsonValue v;
    v.type = JsonValue::Type::Bool;
    v.bool_val = value;
    entries_.push_back(Entry{std::move(key), std::move(v)});
}

void JsonObjectWriter::set_number(std::string key, double value) {
    JsonValue v;
    v.type = JsonValue::Type::Number;
    v.number_val = value;
    entries_.push_back(Entry{std::move(key), std::move(v)});
}

void JsonObjectWriter::set_int(std::string key, std::int64_t value) {
    set_number(std::move(key), static_cast<double>(value));
}

void JsonObjectWriter::set_string(std::string key, std::string value) {
    JsonValue v;
    v.type = JsonValue::Type::String;
    v.string_val = std::move(value);
    entries_.push_back(Entry{std::move(key), std::move(v)});
}

std::string JsonObjectWriter::to_string(int indent_spaces) const {
    if (entries_.empty()) {
        return "{}\n";
    }
    std::ostringstream out;
    out << "{\n";
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        write_indent(out, 1, indent_spaces);
        out << '"' << escape_json_string(entries_[i].key) << "\": ";
        write_value(out, entries_[i].value, 1, indent_spaces);
        if (i + 1 < entries_.size()) out << ',';
        out << '\n';
    }
    out << "}\n";
    return out.str();
}

} // namespace mycds::gui
