#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/websocket.hpp"
#include "lunebar/platform/soup_http_client.hpp"

#include <chrono>

namespace lunebar::platform {

/// `core::WebSocketClient` on the libsoup session of an `SoupHttpClient`, pinged to keep each
/// connection alive. Reconnecting and matching replies are the JS layer's.
class SoupWebSocketClient final : public core::WebSocketClient {
public:
    static constexpr std::chrono::milliseconds kConnectTimeout{10'000};
    /// Seconds between pings, and how long a pong may take before the connection counts as lost.
    static constexpr unsigned kKeepaliveSeconds = 30;
    static constexpr unsigned kPongTimeoutSeconds = 10;

    SoupWebSocketClient(core::Scheduler& scheduler, SoupHttpClient& http) noexcept
        : scheduler_(scheduler), http_(http) {}

    [[nodiscard]] std::unique_ptr<core::WebSocketConnection>
    connect(core::WebSocketRequest request, core::WebSocketCallbacks callbacks) override;

private:
    core::Scheduler& scheduler_;
    SoupHttpClient& http_;
};

} // namespace lunebar::platform
