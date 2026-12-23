#include "library/http_client.hpp"

#include "library/library_error.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>

#include <curl/curl.h>

namespace mycds::library {

namespace {

std::size_t write_body_cb(char* ptr, std::size_t size, std::size_t nmemb, void* userdata) {
    const std::size_t total = size * nmemb;
    auto* out = static_cast<std::vector<std::byte>*>(userdata);
    const auto* raw = reinterpret_cast<const std::byte*>(ptr);
    out->insert(out->end(), raw, raw + total);
    return total;
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const unsigned char c : sv) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

std::size_t write_header_cb(char* buffer, std::size_t size, std::size_t nitems, void* userdata) {
    const std::size_t total = size * nitems;
    auto* content_type = static_cast<std::string*>(userdata);
    const std::string_view line(buffer, total);
    static constexpr std::string_view kPrefix = "content-type:";
    if (line.size() >= kPrefix.size() &&
        to_lower_ascii(line.substr(0, kPrefix.size())) == kPrefix) {
        std::string_view val = line.substr(kPrefix.size());
        while (!val.empty() && (val.front() == ' ' || val.front() == '\t')) val.remove_prefix(1);
        while (!val.empty() && (val.back() == '\r' || val.back() == '\n' || val.back() == ' ')) {
            val.remove_suffix(1);
        }
        if (const std::size_t semi = val.find(';'); semi != std::string_view::npos) {
            val = val.substr(0, semi);
            while (!val.empty() && val.back() == ' ') val.remove_suffix(1);
        }
        *content_type = to_lower_ascii(val);
    }
    return total;
}

} // namespace

std::string url_encode(std::string_view input) {
    std::string out;
    out.reserve(input.size() * 2U);
    for (const unsigned char c : input) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            char hex[4]{};
            std::snprintf(hex, sizeof(hex), "%%%02X", static_cast<unsigned int>(c));
            out += hex;
        }
    }
    return out;
}

HttpResponse CurlHttpClient::get(
    const std::string& url,
    const std::string& user_agent,
    long connect_timeout_ms,
    long request_timeout_ms) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        throw LibraryError(LibraryErrorKind::IoError, "Failed to initialize libcurl handle");
    }

    HttpResponse response{};
    char err_buf[CURL_ERROR_SIZE]{};

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent.c_str());
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, connect_timeout_ms);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, request_timeout_ms);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_body_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, write_header_cb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &response.contentType);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, err_buf);

    const CURLcode res = curl_easy_perform(curl);
    if (res == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response.statusCode);
    }
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        throw LibraryError(
            LibraryErrorKind::Offline,
            "HTTP GET failed for '" + url + "': " +
                (err_buf[0] != '\0' ? std::string(err_buf) : std::string(curl_easy_strerror(res))));
    }
    return response;
}

} // namespace mycds::library
