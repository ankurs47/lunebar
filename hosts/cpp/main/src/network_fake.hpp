#pragma once

#include "lunebar/services/network/snapshot.hpp"
#include "lunebar/services/registry.hpp"

#include "service_fakes.hpp"

#include <memory>

namespace lunebar::app {

/// A network snapshot from a test's plain object, with the service's field names: `{ available,
/// state, connectivity, primary, links, has_wifi, wifi_enabled, networks, connections, rx_rate,
/// tx_rate }`.
[[nodiscard]] services::network::Snapshot network_snapshot_of(const contract::Value& value);

/// The fake of `svc.network`: its first snapshot replaces the real backend. Its requests are read
/// as text (`describe`); it follows `{ state, networks, rates }`.
class NetworkFake final : public ServiceFake {
public:
    explicit NetworkFake(services::Registry& registry) : registry_(registry) {}

    void set(const contract::Value& snapshot) override;
    bool set_on_follow(const contract::Value& snapshot) override;
    contract::Value take_requests() override;
    contract::Value following() override;

private:
    services::Registry& registry_;
    std::shared_ptr<services::network::FakeBackend> fake_ =
        std::make_shared<services::network::FakeBackend>();
    bool installed_ = false;
};

} // namespace lunebar::app
