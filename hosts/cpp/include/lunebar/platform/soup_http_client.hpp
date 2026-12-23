#pragma once

#include "lunebar/core/http.hpp"
#include "lunebar/core/scheduler.hpp"

#include <filesystem>
#include <libsoup/soup.h>
#include <memory>
#include <optional>
#include <string>

namespace lunebar::platform {

/// `core::HttpClient` on a libsoup session, on the main context. Conditional requests come from
/// libsoup's cache when there is a directory for it.
class SoupHttpClient final : public core::HttpClient {
public:
    /// What `bar.http` can cache, in bytes.
    static constexpr unsigned kCacheBytes = 4U << 20U;

    /// A session that identifies itself as `user_agent` and caches in `cache_dir` when given.
    SoupHttpClient(core::Scheduler& scheduler, const std::string& user_agent,
                   const std::optional<std::filesystem::path>& cache_dir);
    ~SoupHttpClient() override;
    SoupHttpClient(const SoupHttpClient&) = delete;
    SoupHttpClient& operator=(const SoupHttpClient&) = delete;

    [[nodiscard]] core::Task<core::HttpResponse> send(core::HttpRequest request,
                                                      std::stop_token stop) override;

    /// The libsoup session, for WebSocket connections.
    [[nodiscard]] SoupSession* session() const noexcept;

    /// Waits for the cache's background writes, so the next request sees the entry.
    void flush_cache();

private:
    struct State;

    core::Scheduler& scheduler_;
    std::shared_ptr<State> state_;
};

} // namespace lunebar::platform
