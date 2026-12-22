#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/socket.hpp"

#include <chrono>

namespace lunebar::platform {

/// `core::SocketConnector` on a GIO socket client.
class GioSocketConnector final : public core::SocketConnector {
public:
    /// How long a connection may take before it fails with "connecting timed out".
    static constexpr std::chrono::milliseconds kConnectTimeout{10'000};

    explicit GioSocketConnector(core::Scheduler& scheduler) noexcept : scheduler_(scheduler) {}

    [[nodiscard]] std::unique_ptr<core::SocketConnection>
    connect(std::string path, core::SocketCallbacks callbacks) override;

private:
    core::Scheduler& scheduler_;
};

} // namespace lunebar::platform
