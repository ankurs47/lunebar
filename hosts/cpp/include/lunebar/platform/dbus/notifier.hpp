#pragma once

#include "lunebar/core/notifier.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"

namespace lunebar::platform::dbus {

/// Notifications through `org.freedesktop.Notifications` on `bus`. A failure is logged and the
/// notification counts as not shown (id 0).
class DesktopNotifier final : public core::Notifier {
public:
    DesktopNotifier(core::Scheduler& scheduler, Bus bus)
        : scheduler_(scheduler), bus_(std::move(bus)) {}

    void show(std::uint32_t replaces, std::string_view summary, std::string_view body,
              Shown shown) override;
    void close(std::uint32_t id) override;

private:
    core::Scheduler& scheduler_;
    Bus bus_;
    // Last: the calls in flight are cancelled first.
    core::TaskScope tasks_;
};

} // namespace lunebar::platform::dbus
