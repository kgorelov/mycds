#include "library/library_json.hpp"

#include "library/library_error.hpp"

#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <limits>
#include <sstream>

#include <fcntl.h>
#include <unistd.h>

namespace mycds::library {

namespace {

constexpr int kMaxParseDepth = 64;

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7FU) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFU) {
        out.push_back(static_cast<char>(0xC0U | ((cp >> 6) & 0x1FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0xFFFFU) {
        out.push_back(static_cast<char>(0xE0U | ((cp >> 12) & 0x0FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | ((cp >> 18) & 0x07U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    }
}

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
            fail("Unexpected trailing characters");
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

    void fail(std::string msg) {
        if (error_.empty()) {
            error_ = std::move(msg) + " at offset " + std::to_string(pos_);
        }
    }

    std::optional<JsonValue> parse_value(int depth) {
        if (depth > kMaxParseDepth) {
            fail("Maximum JSON nesting depth exceeded");
            return std::nullopt;
        }
        skip_ws();
        if (pos_ >= input_.size()) {
            fail("Unexpected end of JSON input");
            return std::nullopt;
        }

        const char ch = input_[pos_];
        if (ch == '{') return parse_object(depth + 1);
        if (ch == '[') return parse_array(depth + 1);
        if (ch == '"') {
            auto s = parse_string();
            if (!s.has_value()) {
                return std::nullopt;
            }
            return JsonValue::make_string(std::move(*s));
        }
        if (ch == 't') return parse_literal("true", JsonValue::make_bool(true));
        if (ch == 'f') return parse_literal("false", JsonValue::make_bool(false));
        if (ch == 'n') return parse_literal("null", JsonValue::make_null());
        if (ch == '-' || std::isdigit(static_cast<unsigned char>(ch))) {
            return parse_number();
        }
        fail(std::string("Unexpected character '") + ch + "'");
        return std::nullopt;
    }

    std::optional<JsonValue> parse_literal(std::string_view lit, JsonValue out) {
        if (input_.substr(pos_, lit.size()) != lit) {
            fail("Expected literal '" + std::string(lit) + "'");
            return std::nullopt;
        }
        pos_ += lit.size();
        return out;
    }

    bool parse_hex4(std::uint32_t& out) noexcept {
        if (pos_ + 4U > input_.size()) {
            return false;
        }
        std::uint32_t cp = 0;
        for (int i = 0; i < 4; ++i) {
            const char h = input_[pos_++];
            cp <<= 4;
            if (h >= '0' && h <= '9') cp |= static_cast<std::uint32_t>(h - '0');
            else if (h >= 'a' && h <= 'f') cp |= static_cast<std::uint32_t>(10 + (h - 'a'));
            else if (h >= 'A' && h <= 'F') cp |= static_cast<std::uint32_t>(10 + (h - 'A'));
            else return false;
        }
        out = cp;
        return true;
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
            if (static_cast<unsigned char>(ch) < 0x20U) {
                fail("Unescaped control character in JSON string");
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
                        std::uint32_t cp = 0;
                        if (!parse_hex4(cp)) {
                            fail("Invalid \\u escape sequence");
                            return std::nullopt;
                        }
                        if (cp >= 0xD800U && cp <= 0xDBFFU) {
                            if (pos_ + 2U > input_.size() ||
                                input_[pos_] != '\\' || input_[pos_ + 1U] != 'u') {
                                fail("Missing low surrogate in JSON string");
                                return std::nullopt;
                            }
                            pos_ += 2U;
                            std::uint32_t low = 0;
                            if (!parse_hex4(low) || low < 0xDC00U || low > 0xDFFFU) {
                                fail("Invalid low surrogate in JSON string");
                                return std::nullopt;
                            }
                            cp = 0x10000U + (((cp - 0xD800U) << 10) | (low - 0xDC00U));
                        } else if (cp >= 0xDC00U && cp <= 0xDFFFU) {
                            fail("Unexpected lone low surrogate in JSON string");
                            return std::nullopt;
                        }
                        append_utf8(result, cp);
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
        fail("Unterminated JSON string");
        return std::nullopt;
    }

    std::optional<JsonValue> parse_number() {
        const std::size_t start = pos_;
        const bool is_negative = (input_[pos_] == '-');
        if (is_negative) {
            ++pos_;
        }
        if (pos_ >= input_.size()) {
            fail("Invalid number");
            return std::nullopt;
        }
        if (input_[pos_] == '0') {
            ++pos_;
        } else if (std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
            while (pos_ < input_.size() &&
                   std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
                ++pos_;
            }
        } else {
            fail("Invalid number");
            return std::nullopt;
        }

        bool is_float = false;
        if (pos_ < input_.size() && input_[pos_] == '.') {
            is_float = true;
            ++pos_;
            if (pos_ >= input_.size() ||
                !std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
                fail("Invalid fractional part in number");
                return std::nullopt;
            }
            while (pos_ < input_.size() &&
                   std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
                ++pos_;
            }
        }
        if (pos_ < input_.size() && (input_[pos_] == 'e' || input_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < input_.size() && (input_[pos_] == '+' || input_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= input_.size() ||
                !std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
                fail("Invalid exponent in number");
                return std::nullopt;
            }
            while (pos_ < input_.size() &&
                   std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
                ++pos_;
            }
        }

        const std::string_view token = input_.substr(start, pos_ - start);
        if (!is_float) {
            if (is_negative) {
                std::int64_t val = 0;
                const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), val);
                if (ec == std::errc() && ptr == token.data() + token.size()) {
                    return JsonValue::make_int(val);
                }
            } else {
                std::uint64_t uval = 0;
                const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), uval);
                if (ec == std::errc() && ptr == token.data() + token.size()) {
                    return JsonValue::make_uint(uval);
                }
            }
        }

        try {
            const double dval = std::stod(std::string(token));
            if (!std::isfinite(dval)) {
                fail("Non-finite number");
                return std::nullopt;
            }
            return JsonValue::make_double(dval);
        } catch (...) {
            fail("Number out of range");
            return std::nullopt;
        }
    }

    std::optional<JsonValue> parse_array(int depth) {
        ++pos_; // '['
        JsonValue arr = JsonValue::make_array();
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
                fail("Unterminated JSON array");
                return std::nullopt;
            }
            if (input_[pos_] == ']') {
                ++pos_;
                return arr;
            }
            if (input_[pos_] != ',') {
                fail("Expected ',' or ']' in JSON array");
                return std::nullopt;
            }
            ++pos_;
        }
    }

    std::optional<JsonValue> parse_object(int depth) {
        ++pos_; // '{'
        JsonValue obj = JsonValue::make_object();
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
                fail("Unterminated JSON object");
                return std::nullopt;
            }
            if (input_[pos_] == '}') {
                ++pos_;
                return obj;
            }
            if (input_[pos_] != ',') {
                fail("Expected ',' or '}' in JSON object");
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

void write_value(std::ostringstream& out, const JsonValue& val, int level, int indent_spaces) {
    switch (val.type) {
        case JsonValue::Type::Null:
            out << "null";
            break;
        case JsonValue::Type::Bool:
            out << (val.bool_val ? "true" : "false");
            break;
        case JsonValue::Type::Int:
            out << val.int_val;
            break;
        case JsonValue::Type::UInt:
            out << val.uint_val;
            break;
        case JsonValue::Type::Double:
            if (!std::isfinite(val.double_val)) {
                out << "null";
            } else {
                out << std::setprecision(15) << val.double_val;
            }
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
                if (i + 1U < val.array_val.size()) {
                    out << ',';
                }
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
                if (++idx < val.object_val.size()) {
                    out << ',';
                }
                out << '\n';
            }
            write_indent(out, level, indent_spaces);
            out << '}';
            break;
        }
    }
}

const char* track_type_to_string(mycds::TrackType type) noexcept {
    switch (type) {
        case mycds::TrackType::Audio: return "audio";
        case mycds::TrackType::Data: return "data";
        case mycds::TrackType::Unknown: return "unknown";
    }
    return "unknown";
}

mycds::TrackType parse_track_type(std::string_view s) noexcept {
    if (s == "audio") return mycds::TrackType::Audio;
    if (s == "data") return mycds::TrackType::Data;
    return mycds::TrackType::Unknown;
}

std::string require_string(const JsonValue& obj, std::string_view key, std::string_view context) {
    const auto s = obj.get_string(key);
    if (!s.has_value()) {
        throw LibraryError(
            LibraryErrorKind::CorruptData,
            std::string(context) + ": missing or invalid string field '" + std::string(key) + "'");
    }
    return std::string(*s);
}

void fsync_parent_dir(const std::filesystem::path& path) noexcept {
    const std::filesystem::path parent = path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
    const int dir_fd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY);
    if (dir_fd >= 0) {
        (void)::fsync(dir_fd);
        (void)::close(dir_fd);
    }
}

} // namespace

std::optional<std::int64_t> JsonValue::get_int(std::string_view key) const noexcept {
    const JsonValue* v = find(key);
    if (!v) {
        return std::nullopt;
    }
    if (v->type == Type::Int) {
        return v->int_val;
    }
    if (v->type == Type::UInt &&
        v->uint_val <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        return static_cast<std::int64_t>(v->uint_val);
    }
    return std::nullopt;
}

std::optional<std::uint64_t> JsonValue::get_uint(std::string_view key) const noexcept {
    const JsonValue* v = find(key);
    if (!v) {
        return std::nullopt;
    }
    if (v->type == Type::UInt) {
        return v->uint_val;
    }
    if (v->type == Type::Int && v->int_val >= 0) {
        return static_cast<std::uint64_t>(v->int_val);
    }
    return std::nullopt;
}

std::optional<JsonValue> parse_json(std::string_view input, std::string* error_out) {
    JsonParser parser(input);
    return parser.parse(error_out);
}

std::string escape_json_string(std::string_view input) {
    std::string out;
    out.reserve(input.size() + 8U);
    for (const unsigned char c : input) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20U) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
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

const char* to_string(LibraryType type) noexcept {
    switch (type) {
        case LibraryType::LocalFilesystem: return "local_filesystem";
        case LibraryType::Mock: return "mock";
        case LibraryType::RemoteObjectStore: return "remote_object_store";
    }
    return "local_filesystem";
}

std::optional<LibraryType> parse_library_type(std::string_view s) noexcept {
    if (s == "local_filesystem") return LibraryType::LocalFilesystem;
    if (s == "mock") return LibraryType::Mock;
    if (s == "remote_object_store") return LibraryType::RemoteObjectStore;
    return std::nullopt;
}

const char* to_string(DiscKind kind) noexcept {
    switch (kind) {
        case DiscKind::Cdda: return "cdda";
        case DiscKind::MetadataOnly: return "metadata_only";
    }
    return "cdda";
}

std::optional<DiscKind> parse_disc_kind(std::string_view s) noexcept {
    if (s == "cdda") return DiscKind::Cdda;
    if (s == "metadata_only") return DiscKind::MetadataOnly;
    return std::nullopt;
}

const char* to_string(DescriptorFormat fmt) noexcept {
    switch (fmt) {
        case DescriptorFormat::Toc: return "toc";
        case DescriptorFormat::Cue: return "cue";
    }
    return "cue";
}

std::optional<DescriptorFormat> parse_descriptor_format(std::string_view s) noexcept {
    if (s == "toc") return DescriptorFormat::Toc;
    if (s == "cue") return DescriptorFormat::Cue;
    return std::nullopt;
}

const char* to_string(AudioEncoding enc) noexcept {
    switch (enc) {
        case AudioEncoding::RawPcmLe: return "raw_pcm_le";
        case AudioEncoding::RawPcmBe: return "raw_pcm_be";
        case AudioEncoding::Flac: return "flac";
        case AudioEncoding::Wav: return "wav";
    }
    return "raw_pcm_le";
}

std::optional<AudioEncoding> parse_audio_encoding(std::string_view s) noexcept {
    if (s == "raw_pcm_le") return AudioEncoding::RawPcmLe;
    if (s == "raw_pcm_be") return AudioEncoding::RawPcmBe;
    if (s == "flac") return AudioEncoding::Flac;
    if (s == "wav") return AudioEncoding::Wav;
    return std::nullopt;
}

const char* to_string(ArtworkRole role) noexcept {
    switch (role) {
        case ArtworkRole::FrontCover: return "front_cover";
        case ArtworkRole::BackInlay: return "back_inlay";
        case ArtworkRole::Booklet: return "booklet";
        case ArtworkRole::DiscArt: return "disc_art";
        case ArtworkRole::Matrix: return "matrix";
        case ArtworkRole::Other: return "other";
    }
    return "other";
}

std::optional<ArtworkRole> parse_artwork_role(std::string_view s) noexcept {
    if (s == "front_cover") return ArtworkRole::FrontCover;
    if (s == "back_inlay") return ArtworkRole::BackInlay;
    if (s == "booklet") return ArtworkRole::Booklet;
    if (s == "disc_art") return ArtworkRole::DiscArt;
    if (s == "matrix") return ArtworkRole::Matrix;
    if (s == "other") return ArtworkRole::Other;
    return std::nullopt;
}

const char* to_string(ArtworkVariant variant) noexcept {
    switch (variant) {
        case ArtworkVariant::Original: return "original";
        case ArtworkVariant::ThumbnailSmall: return "thumbnail_small";
        case ArtworkVariant::ThumbnailMedium: return "thumbnail_medium";
    }
    return "original";
}

std::optional<ArtworkVariant> parse_artwork_variant(std::string_view s) noexcept {
    if (s == "original") return ArtworkVariant::Original;
    if (s == "thumbnail_small") return ArtworkVariant::ThumbnailSmall;
    if (s == "thumbnail_medium") return ArtworkVariant::ThumbnailMedium;
    return std::nullopt;
}

JsonValue to_json(const LibraryInfo& info) {
    JsonValue obj = JsonValue::make_object();
    obj.object_val["libraryId"] = JsonValue::make_string(info.libraryId);
    obj.object_val["displayName"] = JsonValue::make_string(info.displayName);
    obj.object_val["type"] = JsonValue::make_string(to_string(info.type));
    obj.object_val["readOnly"] = JsonValue::make_bool(info.readOnly);
    obj.object_val["online"] = JsonValue::make_bool(info.online);
    obj.object_val["catalogRevision"] = JsonValue::make_uint(info.catalogRevision);
    obj.object_val["uriOrPath"] = JsonValue::make_string(info.uriOrPath);
    JsonValue opts = JsonValue::make_object();
    for (const auto& [k, v] : info.backendOptions) {
        opts.object_val[k] = JsonValue::make_string(v);
    }
    obj.object_val["backendOptions"] = std::move(opts);
    return obj;
}

LibraryInfo library_info_from_json(const JsonValue& root) {
    if (root.type != JsonValue::Type::Object) {
        throw LibraryError(LibraryErrorKind::CorruptData, "LibraryInfo JSON must be an object");
    }
    LibraryInfo info{};
    info.libraryId = require_string(root, "libraryId", "LibraryInfo");
    if (const auto s = root.get_string("displayName")) info.displayName = std::string(*s);
    if (const auto s = root.get_string("type")) {
        if (const auto t = parse_library_type(*s)) info.type = *t;
    }
    info.readOnly = root.get_bool("readOnly").value_or(false);
    info.online = root.get_bool("online").value_or(true);
    info.catalogRevision = root.get_uint("catalogRevision").value_or(0);
    if (const auto s = root.get_string("uriOrPath")) info.uriOrPath = std::string(*s);
    if (const JsonValue* opts = root.get_object("backendOptions")) {
        for (const auto& [k, v] : opts->object_val) {
            if (v.type == JsonValue::Type::String) {
                info.backendOptions[k] = v.string_val;
            }
        }
    }
    return info;
}

JsonValue to_json(const DiscRecord& record) {
    JsonValue obj = JsonValue::make_object();
    obj.object_val["schemaVersion"] = JsonValue::make_uint(1);
    obj.object_val["discUid"] = JsonValue::make_string(record.discUid);
    obj.object_val["metaRevision"] = JsonValue::make_uint(record.metaRevision);
    obj.object_val["artworkRevision"] = JsonValue::make_uint(record.artworkRevision);
    obj.object_val["kind"] = JsonValue::make_string(to_string(record.kind));
    obj.object_val["edition"] = JsonValue::make_string(record.edition);
    obj.object_val["addedAtIso"] = JsonValue::make_string(record.addedAtIso);
    obj.object_val["updatedAtIso"] = JsonValue::make_string(record.updatedAtIso);
    obj.object_val["tocSignature"] = JsonValue::make_string(record.tocSignature);

    // DiscInfo
    JsonValue di = JsonValue::make_object();
    di.object_val["firstTrack"] = JsonValue::make_int(record.discInfo.firstTrack);
    di.object_val["lastTrack"] = JsonValue::make_int(record.discInfo.lastTrack);
    di.object_val["startLba"] = JsonValue::make_int(record.discInfo.startLba);
    di.object_val["endLba"] = JsonValue::make_int(record.discInfo.endLba);
    di.object_val["sessions"] = JsonValue::make_int(record.discInfo.sessions);
    di.object_val["rawStartSector"] = JsonValue::make_int(record.discInfo.rawStartSector);
    di.object_val["rawEndSector"] = JsonValue::make_int(record.discInfo.rawEndSector);
    obj.object_val["discInfo"] = std::move(di);

    // Tracks
    JsonValue tracks_arr = JsonValue::make_array();
    for (const auto& trk : record.tracks) {
        JsonValue t = JsonValue::make_object();
        t.object_val["number"] = JsonValue::make_int(trk.number);
        t.object_val["type"] = JsonValue::make_string(track_type_to_string(trk.type));
        t.object_val["startLba"] = JsonValue::make_int(trk.startLba);
        t.object_val["endLba"] = JsonValue::make_int(trk.endLba);
        t.object_val["index01Lba"] = JsonValue::make_int(trk.index01Lba);
        t.object_val["pregapStartLba"] = trk.pregapStartLba.has_value()
            ? JsonValue::make_int(*trk.pregapStartLba) : JsonValue::make_null();
        t.object_val["pregapLength"] = trk.pregapLength.has_value()
            ? JsonValue::make_int(*trk.pregapLength) : JsonValue::make_null();
        t.object_val["pregapInFile"] = JsonValue::make_bool(trk.pregapInFile);
        t.object_val["postgapLength"] = JsonValue::make_int(trk.postgapLength);

        JsonValue idx_arr = JsonValue::make_array();
        for (const auto& idx : trk.indexes) {
            JsonValue iv = JsonValue::make_object();
            iv.object_val["trackNumber"] = JsonValue::make_int(idx.trackNumber);
            iv.object_val["number"] = JsonValue::make_int(idx.number);
            iv.object_val["lba"] = JsonValue::make_int(idx.lba);
            iv.object_val["explicitFromSource"] = JsonValue::make_bool(idx.explicitFromSource);
            idx_arr.array_val.push_back(std::move(iv));
        }
        t.object_val["indexes"] = std::move(idx_arr);
        tracks_arr.array_val.push_back(std::move(t));
    }
    obj.object_val["tracks"] = std::move(tracks_arr);

    // DiscMetadata
    JsonValue dm = JsonValue::make_object();
    dm.object_val["title"] = JsonValue::make_string(record.discMetadata.title);
    dm.object_val["performer"] = JsonValue::make_string(record.discMetadata.performer);
    dm.object_val["songwriter"] = JsonValue::make_string(record.discMetadata.songwriter);
    dm.object_val["catalog"] = JsonValue::make_string(record.discMetadata.catalog);
    dm.object_val["genre"] = JsonValue::make_string(record.discMetadata.genre);
    dm.object_val["releaseYear"] = record.discMetadata.releaseYear.has_value()
        ? JsonValue::make_int(*record.discMetadata.releaseYear) : JsonValue::make_null();
    dm.object_val["databaseProvider"] = JsonValue::make_string(record.discMetadata.databaseProvider);
    dm.object_val["databaseDiscId"] = JsonValue::make_string(record.discMetadata.databaseDiscId);
    dm.object_val["externalRecordId"] = JsonValue::make_string(record.discMetadata.externalRecordId);
    dm.object_val["lookupTimestamp"] = JsonValue::make_string(record.discMetadata.lookupTimestamp);
    dm.object_val["userCorrected"] = JsonValue::make_bool(record.discMetadata.userCorrected);
    dm.object_val["userNotes"] = JsonValue::make_string(record.discMetadata.userNotes);
    dm.object_val["comment"] = JsonValue::make_string(record.discMetadata.comment);
    obj.object_val["discMetadata"] = std::move(dm);

    // TrackMetadata
    JsonValue tm_arr = JsonValue::make_array();
    for (const auto& tm : record.trackMetadata) {
        JsonValue t = JsonValue::make_object();
        t.object_val["trackNumber"] = JsonValue::make_int(tm.trackNumber);
        t.object_val["title"] = JsonValue::make_string(tm.title);
        t.object_val["performer"] = JsonValue::make_string(tm.performer);
        t.object_val["songwriter"] = JsonValue::make_string(tm.songwriter);
        t.object_val["isrc"] = JsonValue::make_string(tm.isrc);
        tm_arr.array_val.push_back(std::move(t));
    }
    obj.object_val["trackMetadata"] = std::move(tm_arr);

    // Formats
    JsonValue fmt_arr = JsonValue::make_array();
    for (const auto& fmt : record.formats) {
        JsonValue f = JsonValue::make_object();
        f.object_val["formatId"] = JsonValue::make_string(fmt.formatId);
        f.object_val["descriptor"] = JsonValue::make_string(to_string(fmt.descriptor));
        f.object_val["encoding"] = JsonValue::make_string(to_string(fmt.encoding));
        f.object_val["descriptorFilename"] = JsonValue::make_string(fmt.descriptorFilename);
        JsonValue files = JsonValue::make_array();
        for (const auto& fn : fmt.dataFiles) {
            files.array_val.push_back(JsonValue::make_string(fn));
        }
        f.object_val["dataFiles"] = std::move(files);
        f.object_val["totalBytes"] = JsonValue::make_uint(fmt.totalBytes);
        f.object_val["lossless"] = JsonValue::make_bool(fmt.lossless);
        fmt_arr.array_val.push_back(std::move(f));
    }
    obj.object_val["formats"] = std::move(fmt_arr);

    // Artworks
    JsonValue art_arr = JsonValue::make_array();
    for (const auto& art : record.artworks) {
        JsonValue a = JsonValue::make_object();
        a.object_val["role"] = JsonValue::make_string(to_string(art.role));
        a.object_val["index"] = JsonValue::make_uint(art.index);
        a.object_val["label"] = JsonValue::make_string(art.label);
        a.object_val["subtitle"] = JsonValue::make_string(art.subtitle);
        a.object_val["mimeType"] = JsonValue::make_string(art.mimeType);
        a.object_val["width"] = JsonValue::make_uint(art.width);
        a.object_val["height"] = JsonValue::make_uint(art.height);
        a.object_val["byteSize"] = JsonValue::make_uint(art.byteSize);
        a.object_val["sha256"] = JsonValue::make_string(art.sha256);
        art_arr.array_val.push_back(std::move(a));
    }
    obj.object_val["artworks"] = std::move(art_arr);

    // Editorial articles
    JsonValue ed_arr = JsonValue::make_array();
    for (const auto& ed : record.editorialArticles) {
        JsonValue e = JsonValue::make_object();
        e.object_val["sourceName"] = JsonValue::make_string(ed.sourceName);
        e.object_val["sourceUrl"] = JsonValue::make_string(ed.sourceUrl);
        e.object_val["language"] = JsonValue::make_string(ed.language);
        e.object_val["text"] = JsonValue::make_string(ed.text);
        ed_arr.array_val.push_back(std::move(e));
    }
    obj.object_val["editorialArticles"] = std::move(ed_arr);

    return obj;
}

DiscRecord disc_record_from_json(const JsonValue& root) {
    if (root.type != JsonValue::Type::Object) {
        throw LibraryError(LibraryErrorKind::CorruptData, "DiscRecord JSON must be an object");
    }
    DiscRecord rec{};
    rec.discUid = require_string(root, "discUid", "DiscRecord");
    rec.metaRevision = root.get_uint("metaRevision").value_or(1);
    rec.artworkRevision = root.get_uint("artworkRevision").value_or(1);
    if (const auto s = root.get_string("kind")) {
        if (const auto k = parse_disc_kind(*s)) rec.kind = *k;
    }
    if (const auto s = root.get_string("edition")) rec.edition = std::string(*s);
    if (const auto s = root.get_string("addedAtIso")) rec.addedAtIso = std::string(*s);
    if (const auto s = root.get_string("updatedAtIso")) rec.updatedAtIso = std::string(*s);
    if (const auto s = root.get_string("tocSignature")) rec.tocSignature = std::string(*s);

    if (const JsonValue* di = root.get_object("discInfo")) {
        rec.discInfo.firstTrack = static_cast<int>(di->get_int("firstTrack").value_or(0));
        rec.discInfo.lastTrack = static_cast<int>(di->get_int("lastTrack").value_or(0));
        rec.discInfo.startLba = di->get_int("startLba").value_or(0);
        rec.discInfo.endLba = di->get_int("endLba").value_or(0);
        rec.discInfo.sessions = static_cast<int>(di->get_int("sessions").value_or(1));
        rec.discInfo.rawStartSector = di->get_int("rawStartSector").value_or(0);
        rec.discInfo.rawEndSector = di->get_int("rawEndSector").value_or(0);
    }

    if (const JsonValue* tracks = root.get_array("tracks")) {
        for (const auto& t : tracks->array_val) {
            if (t.type != JsonValue::Type::Object) continue;
            mycds::TrackInfo ti{};
            ti.number = static_cast<int>(t.get_int("number").value_or(0));
            if (const auto s = t.get_string("type")) ti.type = parse_track_type(*s);
            ti.startLba = t.get_int("startLba").value_or(0);
            ti.endLba = t.get_int("endLba").value_or(0);
            ti.index01Lba = t.get_int("index01Lba").value_or(0);
            ti.pregapStartLba = t.get_int("pregapStartLba");
            ti.pregapLength = t.get_int("pregapLength");
            ti.pregapInFile = t.get_bool("pregapInFile").value_or(false);
            ti.postgapLength = t.get_int("postgapLength").value_or(0);
            if (const JsonValue* idxs = t.get_array("indexes")) {
                for (const auto& iv : idxs->array_val) {
                    if (iv.type != JsonValue::Type::Object) continue;
                    mycds::IndexInfo idx{};
                    idx.trackNumber = static_cast<int>(iv.get_int("trackNumber").value_or(ti.number));
                    idx.number = static_cast<int>(iv.get_int("number").value_or(0));
                    idx.lba = iv.get_int("lba").value_or(0);
                    idx.explicitFromSource = iv.get_bool("explicitFromSource").value_or(true);
                    ti.indexes.push_back(idx);
                }
            }
            rec.tracks.push_back(std::move(ti));
        }
    }

    if (const JsonValue* dm = root.get_object("discMetadata")) {
        if (const auto s = dm->get_string("title")) rec.discMetadata.title = std::string(*s);
        if (const auto s = dm->get_string("performer")) rec.discMetadata.performer = std::string(*s);
        if (const auto s = dm->get_string("songwriter")) rec.discMetadata.songwriter = std::string(*s);
        if (const auto s = dm->get_string("catalog")) rec.discMetadata.catalog = std::string(*s);
        if (const auto s = dm->get_string("genre")) rec.discMetadata.genre = std::string(*s);
        if (const auto y = dm->get_int("releaseYear")) rec.discMetadata.releaseYear = static_cast<int>(*y);
        if (const auto s = dm->get_string("databaseProvider")) rec.discMetadata.databaseProvider = std::string(*s);
        if (const auto s = dm->get_string("databaseDiscId")) rec.discMetadata.databaseDiscId = std::string(*s);
        if (const auto s = dm->get_string("externalRecordId")) rec.discMetadata.externalRecordId = std::string(*s);
        if (const auto s = dm->get_string("lookupTimestamp")) rec.discMetadata.lookupTimestamp = std::string(*s);
        rec.discMetadata.userCorrected = dm->get_bool("userCorrected").value_or(false);
        if (const auto s = dm->get_string("userNotes")) rec.discMetadata.userNotes = std::string(*s);
        if (const auto s = dm->get_string("comment")) rec.discMetadata.comment = std::string(*s);
    }

    if (const JsonValue* tms = root.get_array("trackMetadata")) {
        for (const auto& t : tms->array_val) {
            if (t.type != JsonValue::Type::Object) continue;
            mycds::TrackMetadata tm{};
            tm.trackNumber = static_cast<int>(t.get_int("trackNumber").value_or(0));
            if (const auto s = t.get_string("title")) tm.title = std::string(*s);
            if (const auto s = t.get_string("performer")) tm.performer = std::string(*s);
            if (const auto s = t.get_string("songwriter")) tm.songwriter = std::string(*s);
            if (const auto s = t.get_string("isrc")) tm.isrc = std::string(*s);
            rec.trackMetadata.push_back(std::move(tm));
        }
    }

    if (const JsonValue* fmts = root.get_array("formats")) {
        for (const auto& f : fmts->array_val) {
            if (f.type != JsonValue::Type::Object) continue;
            DiscDataFormat fmt{};
            if (const auto s = f.get_string("formatId")) fmt.formatId = std::string(*s);
            if (const auto s = f.get_string("descriptor")) {
                if (const auto d = parse_descriptor_format(*s)) fmt.descriptor = *d;
            }
            if (const auto s = f.get_string("encoding")) {
                if (const auto e = parse_audio_encoding(*s)) fmt.encoding = *e;
            }
            if (const auto s = f.get_string("descriptorFilename")) fmt.descriptorFilename = std::string(*s);
            if (const JsonValue* files = f.get_array("dataFiles")) {
                for (const auto& fn : files->array_val) {
                    if (fn.type == JsonValue::Type::String) {
                        fmt.dataFiles.push_back(fn.string_val);
                    }
                }
            }
            fmt.totalBytes = f.get_uint("totalBytes").value_or(0);
            fmt.lossless = f.get_bool("lossless").value_or(true);
            rec.formats.push_back(std::move(fmt));
        }
    }

    if (const JsonValue* arts = root.get_array("artworks")) {
        for (const auto& a : arts->array_val) {
            if (a.type != JsonValue::Type::Object) continue;
            ArtworkDescriptor art{};
            if (const auto s = a.get_string("role")) {
                if (const auto r = parse_artwork_role(*s)) art.role = *r;
            }
            art.index = static_cast<std::uint32_t>(a.get_uint("index").value_or(0));
            if (const auto s = a.get_string("label")) art.label = std::string(*s);
            if (const auto s = a.get_string("subtitle")) art.subtitle = std::string(*s);
            if (const auto s = a.get_string("mimeType")) art.mimeType = std::string(*s);
            art.width = static_cast<std::uint32_t>(a.get_uint("width").value_or(0));
            art.height = static_cast<std::uint32_t>(a.get_uint("height").value_or(0));
            art.byteSize = a.get_uint("byteSize").value_or(0);
            if (const auto s = a.get_string("sha256")) art.sha256 = std::string(*s);
            rec.artworks.push_back(std::move(art));
        }
    }

    if (const JsonValue* eds = root.get_array("editorialArticles")) {
        for (const auto& e : eds->array_val) {
            if (e.type != JsonValue::Type::Object) continue;
            EditorialArticle ed{};
            if (const auto s = e.get_string("sourceName")) ed.sourceName = std::string(*s);
            if (const auto s = e.get_string("sourceUrl")) ed.sourceUrl = std::string(*s);
            if (const auto s = e.get_string("language")) ed.language = std::string(*s);
            if (const auto s = e.get_string("text")) ed.text = std::string(*s);
            rec.editorialArticles.push_back(std::move(ed));
        }
    }

    return rec;
}

JsonValue to_json(const DiscSummary& summary) {
    JsonValue obj = JsonValue::make_object();
    obj.object_val["discUid"] = JsonValue::make_string(summary.discUid);
    obj.object_val["metaRevision"] = JsonValue::make_uint(summary.metaRevision);
    obj.object_val["artworkRevision"] = JsonValue::make_uint(summary.artworkRevision);
    obj.object_val["kind"] = JsonValue::make_string(to_string(summary.kind));
    obj.object_val["title"] = JsonValue::make_string(summary.title);
    obj.object_val["performer"] = JsonValue::make_string(summary.performer);
    obj.object_val["edition"] = JsonValue::make_string(summary.edition);
    obj.object_val["genre"] = JsonValue::make_string(summary.genre);
    obj.object_val["releaseYear"] = summary.releaseYear.has_value()
        ? JsonValue::make_int(*summary.releaseYear) : JsonValue::make_null();
    obj.object_val["cddbDiscId"] = JsonValue::make_string(summary.cddbDiscId);
    obj.object_val["tocSignature"] = JsonValue::make_string(summary.tocSignature);
    obj.object_val["addedAtIso"] = JsonValue::make_string(summary.addedAtIso);
    obj.object_val["updatedAtIso"] = JsonValue::make_string(summary.updatedAtIso);
    obj.object_val["trackCount"] = JsonValue::make_int(summary.trackCount);
    obj.object_val["totalDurationSeconds"] = JsonValue::make_int(summary.totalDurationSeconds);
    obj.object_val["hasFrontCover"] = JsonValue::make_bool(summary.hasFrontCover);
    return obj;
}

DiscSummary disc_summary_from_json(const JsonValue& root) {
    if (root.type != JsonValue::Type::Object) {
        throw LibraryError(LibraryErrorKind::CorruptData, "DiscSummary JSON must be an object");
    }
    DiscSummary s{};
    s.discUid = require_string(root, "discUid", "DiscSummary");
    s.metaRevision = root.get_uint("metaRevision").value_or(1);
    s.artworkRevision = root.get_uint("artworkRevision").value_or(1);
    if (const auto str = root.get_string("kind")) {
        if (const auto k = parse_disc_kind(*str)) s.kind = *k;
    }
    if (const auto str = root.get_string("title")) s.title = std::string(*str);
    if (const auto str = root.get_string("performer")) s.performer = std::string(*str);
    if (const auto str = root.get_string("edition")) s.edition = std::string(*str);
    if (const auto str = root.get_string("genre")) s.genre = std::string(*str);
    if (const auto y = root.get_int("releaseYear")) s.releaseYear = static_cast<int>(*y);
    if (const auto str = root.get_string("cddbDiscId")) s.cddbDiscId = std::string(*str);
    if (const auto str = root.get_string("tocSignature")) s.tocSignature = std::string(*str);
    if (const auto str = root.get_string("addedAtIso")) s.addedAtIso = std::string(*str);
    if (const auto str = root.get_string("updatedAtIso")) s.updatedAtIso = std::string(*str);
    s.trackCount = static_cast<int>(root.get_int("trackCount").value_or(0));
    s.totalDurationSeconds = static_cast<int>(root.get_int("totalDurationSeconds").value_or(0));
    s.hasFrontCover = root.get_bool("hasFrontCover").value_or(false);
    return s;
}

JsonValue to_json(const PlaylistSummary& summary) {
    JsonValue obj = JsonValue::make_object();
    obj.object_val["playlistId"] = JsonValue::make_string(summary.playlistId);
    obj.object_val["revision"] = JsonValue::make_uint(summary.revision);
    obj.object_val["name"] = JsonValue::make_string(summary.name);
    obj.object_val["description"] = JsonValue::make_string(summary.description);
    obj.object_val["itemCount"] = JsonValue::make_uint(static_cast<std::uint64_t>(summary.itemCount));
    obj.object_val["totalDurationSeconds"] = JsonValue::make_int(summary.totalDurationSeconds);
    obj.object_val["updatedAtIso"] = JsonValue::make_string(summary.updatedAtIso);
    return obj;
}

PlaylistSummary playlist_summary_from_json(const JsonValue& root) {
    if (root.type != JsonValue::Type::Object) {
        throw LibraryError(LibraryErrorKind::CorruptData, "PlaylistSummary JSON must be an object");
    }
    PlaylistSummary ps{};
    ps.playlistId = require_string(root, "playlistId", "PlaylistSummary");
    ps.revision = root.get_uint("revision").value_or(1);
    if (const auto s = root.get_string("name")) ps.name = std::string(*s);
    if (const auto s = root.get_string("description")) ps.description = std::string(*s);
    ps.itemCount = static_cast<std::size_t>(root.get_uint("itemCount").value_or(0));
    ps.totalDurationSeconds = static_cast<int>(root.get_int("totalDurationSeconds").value_or(0));
    if (const auto s = root.get_string("updatedAtIso")) ps.updatedAtIso = std::string(*s);
    return ps;
}

JsonValue to_json(const Playlist& playlist) {
    JsonValue obj = JsonValue::make_object();
    obj.object_val["schemaVersion"] = JsonValue::make_uint(1);
    obj.object_val["summary"] = to_json(playlist.summary);
    JsonValue items = JsonValue::make_array();
    for (const auto& item : playlist.items) {
        JsonValue iv = JsonValue::make_object();
        iv.object_val["discUid"] = JsonValue::make_string(item.discUid);
        iv.object_val["trackNumber"] = JsonValue::make_int(item.trackNumber);
        iv.object_val["cachedTrackTitle"] = JsonValue::make_string(item.cachedTrackTitle);
        iv.object_val["cachedPerformer"] = JsonValue::make_string(item.cachedPerformer);
        iv.object_val["cachedAlbumTitle"] = JsonValue::make_string(item.cachedAlbumTitle);
        iv.object_val["cachedDurationSeconds"] = JsonValue::make_int(item.cachedDurationSeconds);
        items.array_val.push_back(std::move(iv));
    }
    obj.object_val["items"] = std::move(items);
    return obj;
}

Playlist playlist_from_json(const JsonValue& root) {
    if (root.type != JsonValue::Type::Object) {
        throw LibraryError(LibraryErrorKind::CorruptData, "Playlist JSON must be an object");
    }
    Playlist pl{};
    if (const JsonValue* sum = root.get_object("summary")) {
        pl.summary = playlist_summary_from_json(*sum);
    } else {
        throw LibraryError(LibraryErrorKind::CorruptData, "Playlist JSON missing 'summary' object");
    }
    if (const JsonValue* items = root.get_array("items")) {
        for (const auto& iv : items->array_val) {
            if (iv.type != JsonValue::Type::Object) continue;
            PlaylistItem item{};
            item.discUid = require_string(iv, "discUid", "PlaylistItem");
            item.trackNumber = static_cast<int>(iv.get_int("trackNumber").value_or(1));
            if (const auto s = iv.get_string("cachedTrackTitle")) item.cachedTrackTitle = std::string(*s);
            if (const auto s = iv.get_string("cachedPerformer")) item.cachedPerformer = std::string(*s);
            if (const auto s = iv.get_string("cachedAlbumTitle")) item.cachedAlbumTitle = std::string(*s);
            item.cachedDurationSeconds = static_cast<int>(iv.get_int("cachedDurationSeconds").value_or(0));
            pl.items.push_back(std::move(item));
        }
    }
    return pl;
}

std::string current_utc_iso8601() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
    gmtime_r(&tt, &utc);
    char buf[32]{};
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return std::string(buf);
}

void atomic_write_bytes(
    const std::filesystem::path& path,
    std::span<const std::byte> data) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            throw LibraryError(
                LibraryErrorKind::IoError,
                "Failed to create parent directory for '" + path.string() + "': " + ec.message());
        }
    }

    const std::filesystem::path tmp_path =
        path.string() + ".tmp." + std::to_string(static_cast<long>(::getpid()));

    const int fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to open temp file '" + tmp_path.string() + "': " + std::strerror(errno));
    }

    std::size_t written = 0;
    const auto* ptr = reinterpret_cast<const char*>(data.data());
    while (written < data.size()) {
        const ssize_t n = ::write(fd, ptr + written, data.size() - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            const int saved_errno = errno;
            (void)::close(fd);
            std::filesystem::remove(tmp_path, ec);
            throw LibraryError(
                LibraryErrorKind::IoError,
                "Failed to write temp file '" + tmp_path.string() + "': " + std::strerror(saved_errno));
        }
        written += static_cast<std::size_t>(n);
    }

    if (::fsync(fd) != 0) {
        const int saved_errno = errno;
        (void)::close(fd);
        std::filesystem::remove(tmp_path, ec);
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to fsync temp file '" + tmp_path.string() + "': " + std::strerror(saved_errno));
    }
    if (::close(fd) != 0) {
        const int saved_errno = errno;
        std::filesystem::remove(tmp_path, ec);
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to close temp file '" + tmp_path.string() + "': " + std::strerror(saved_errno));
    }

    std::filesystem::rename(tmp_path, path, ec);
    if (ec) {
        const std::string msg = ec.message();
        std::filesystem::remove(tmp_path, ec);
        throw LibraryError(
            LibraryErrorKind::IoError,
            "Failed to atomically rename '" + tmp_path.string() + "' to '" + path.string() + "': " + msg);
    }

    fsync_parent_dir(path);
}

void atomic_write_file(
    const std::filesystem::path& path,
    std::string_view content) {
    atomic_write_bytes(
        path,
        std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(content.data()),
            content.size()));
}

} // namespace mycds::library
