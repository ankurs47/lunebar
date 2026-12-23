#pragma once

#include "lunebar/services/registry.hpp"
#include "lunebar/services/tray/fake.hpp"

#include "service_fakes.hpp"

#include <memory>

namespace lunebar::app {

/// A tray snapshot from a test's plain object: `{ available, items, menus }`, items with the field
/// names of `Item` (`activates: false` for one with no primary action) and `menus` mapping an item
/// id to its entries, which have those of `MenuEntry`.
[[nodiscard]] services::tray::Snapshot tray_snapshot_of(const contract::Value& value);

/// The fake of `svc.tray`: its first snapshot replaces the real backend. Its requests are read as
/// text (`describe`).
class TrayFake final : public ServiceFake {
public:
    explicit TrayFake(services::Registry& registry)
        : registry_(registry), fake_(std::make_shared<services::tray::FakeBackend>()) {}

    void set(const contract::Value& snapshot) override;
    contract::Value take_requests() override;
    contract::Value following() override;

private:
    services::Registry& registry_;
    std::shared_ptr<services::tray::FakeBackend> fake_;
    bool installed_ = false;
};

} // namespace lunebar::app
