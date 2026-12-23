#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace mycds::library {

struct HttpResponse {
    long statusCode{0};
    std::string contentType{};
    std::vector<std::byte> body{};

    [[nodiscard]] bool ok() const noexcept { return statusCode >= 200 && statusCode < 300; }

    [[nodiscard]] std::string bodyAsString() const {
        return std::string(reinterpret_cast<const char*>(body.data()), body.size());
    }
};

/// Mockable binary-safe HTTP GET transport used by enrichment providers.
class IHttpClient {
public:
    virtual ~IHttpClient() = default;

    [[nodiscard]] virtual HttpResponse get(
        const std::string& url,
        const std::string& user_agent,
        long connect_timeout_ms,
        long request_timeout_ms) = 0;
};

/// libcurl-backed implementation of IHttpClient.
class CurlHttpClient final : public IHttpClient {
public:
    HttpResponse get(
        const std::string& url,
        const std::string& user_agent,
        long connect_timeout_ms,
        long request_timeout_ms) override;
};

/// Percent-encodes a string for safe use in HTTP URL path/query segments.
[[nodiscard]] std::string url_encode(std::string_view input);

} // namespace mycds::library
