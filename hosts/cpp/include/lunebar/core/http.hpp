#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"

#include <chrono>
#include <map>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunebar::core {

/// One request, as `bar.http` sends it.
struct HttpRequest {
    std::string method;
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::optional<std::string> body;
    std::chrono::milliseconds timeout{};
};

/// A response of any status.
struct HttpResponse {
    unsigned status = 0;
    std::string reason;
    /// Names in lower case, in the order received.
    std::vector<std::pair<std::string, std::string>> headers;
    /// The bytes as they came; they need not be UTF-8.
    std::string body;
};

/// Sends HTTP requests (implemented on libsoup, and by test fakes). Throws `core::Error`: invalid
/// for a bad method, header or URL; timed out (`timed out after N s`); failed for the rest.
class HttpClient {
public:
    virtual ~HttpClient() = default;

    [[nodiscard]] virtual Task<HttpResponse> send(HttpRequest request, std::stop_token stop) = 0;
};

/// How long the server asked to be left alone: `Retry-After` on a `429` or `503` (seconds, or an
/// HTTP date relative to `now`), or a minute for a `429` without one; capped at an hour. Zero for
/// any other status.
[[nodiscard]] std::chrono::seconds
http_hold_for(unsigned status, std::optional<std::string_view> retry_after,
              std::chrono::system_clock::time_point now = std::chrono::system_clock::now());

/// A client that holds back requests to a host that asked to wait (a `429` or `503`), failing them
/// at once with "<host> asked to wait: N s more" until it passes. Held per lower-case host.
class HoldingHttpClient final : public HttpClient {
public:
    HoldingHttpClient(HttpClient& inner, Scheduler& scheduler) noexcept
        : inner_(inner), scheduler_(scheduler) {}

    [[nodiscard]] Task<HttpResponse> send(HttpRequest request, std::stop_token stop) override;

private:
    HttpClient& inner_;
    Scheduler& scheduler_;
    std::map<std::string, Clock::time_point> held_;
};

/// The value of the first header called `name` (case-insensitive).
[[nodiscard]] std::optional<std::string_view>
find_header(const std::vector<std::pair<std::string, std::string>>& headers, std::string_view name);

/// The lower-case host of an `http(s)` URL, or empty when it has none.
[[nodiscard]] std::string url_host(std::string_view url);

} // namespace lunebar::core
