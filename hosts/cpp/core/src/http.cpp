#include "lunebar/core/http.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/core/lookup.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>
#include <locale>
#include <sstream>

namespace lunebar::core {

namespace {

constexpr std::chrono::seconds kDefaultHold{60};
constexpr std::chrono::seconds kLongestHold{3600};

std::string lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

/// `Retry-After`: whole seconds, or an HTTP date.
std::optional<std::chrono::seconds> retry_after_seconds(std::string_view value,
                                                        std::chrono::system_clock::time_point now) {
    value = trimmed(value);
    long long seconds = 0;
    const auto* const begin = std::to_address(value.begin());
    const auto* const end = std::to_address(value.end());
    const auto parsed = std::from_chars(begin, end, seconds);
    if (parsed.ec == std::errc() && parsed.ptr == end && seconds >= 0) {
        return std::chrono::seconds(seconds);
    }
    // More digits than a number holds: as long a wait as there is (the caller caps it).
    if (parsed.ec == std::errc::result_out_of_range && parsed.ptr == end &&
        std::isdigit(static_cast<unsigned char>(value.front())) != 0) {
        return std::chrono::seconds::max();
    }
    std::istringstream in{std::string(value)};
    // The process locale may be the user's (GTK sets it): HTTP dates are always English.
    in.imbue(std::locale::classic());
    std::chrono::sys_seconds date;
    in >> std::chrono::parse("%a, %d %b %Y %H:%M:%S GMT", date);
    if (in.fail()) {
        return std::nullopt;
    }
    return std::max(std::chrono::seconds(0),
                    std::chrono::duration_cast<std::chrono::seconds>(date - now));
}

} // namespace

std::chrono::seconds http_hold_for(unsigned status, std::optional<std::string_view> retry_after,
                                   std::chrono::system_clock::time_point now) {
    if (status != 429 && status != 503) {
        return std::chrono::seconds(0);
    }
    auto wait = retry_after ? retry_after_seconds(*retry_after, now) : std::nullopt;
    if (!wait && status == 429) {
        wait = kDefaultHold;
    }
    return std::min(wait.value_or(std::chrono::seconds(0)), kLongestHold);
}

std::optional<std::string_view> find_header(const StringPairs& headers, std::string_view name) {
    const auto wanted = lower(name);
    for (const auto& [key, value] : headers) {
        if (lower(key) == wanted) {
            return std::string_view(value);
        }
    }
    return std::nullopt;
}

std::string url_host(std::string_view url) {
    const auto scheme = url.find("://");
    if (scheme == std::string_view::npos) {
        return {};
    }
    url.remove_prefix(scheme + 3);
    url = url.substr(0, url.find_first_of("/?#"));
    if (const auto at = url.rfind('@'); at != std::string_view::npos) {
        url.remove_prefix(at + 1);
    }
    if (url.starts_with('[')) {
        return lower(url.substr(0, url.find(']') + 1));
    }
    return lower(url.substr(0, url.find(':')));
}

Task<HttpResponse> HoldingHttpClient::send(HttpRequest request, std::stop_token stop) {
    const auto host = url_host(request.url);
    const auto now = scheduler_.now();
    std::erase_if(held_, [now](const auto& entry) { return entry.second <= now; });
    if (const auto* const until = find_mapped(held_, host)) {
        const auto left = std::chrono::duration_cast<std::chrono::seconds>(*until - now);
        throw Error::failed(std::format("{} asked to wait: {} s more", host, left.count() + 1));
    }
    const auto method = request.method;
    auto response = co_await inner_.send(std::move(request), std::move(stop));
    log_debug("http", "{} {}: {}", method, host, response.status);
    const auto wait = http_hold_for(response.status, find_header(response.headers, "retry-after"));
    if (wait > std::chrono::seconds(0)) {
        log_warn("http", "{} answered {}: waiting {} s", host, response.status, wait.count());
        // From when the answer came, not when the request left: it may have taken a while.
        held_[host] = scheduler_.now() + wait;
    }
    co_return response;
}

} // namespace lunebar::core
