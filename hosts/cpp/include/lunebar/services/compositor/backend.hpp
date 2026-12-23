#pragma once

// The interface every compositor backend implements (`docs/design/architecture.md`, "Compositor
// backends").

#include "lunebar/core/task.hpp"
#include "lunebar/platform/wayland/registry.hpp"
#include "lunebar/services/caps.hpp"
#include "lunebar/services/compositor/command.hpp"
#include "lunebar/services/compositor/items.hpp"

#include <expected>
#include <stop_token>
#include <string>
#include <string_view>

namespace lunebar::services::compositor {

/// What the compositor probed once, for the backend that starts.
struct Wayland {
    /// The globals the compositor announced, and the registry to bind them from. Null only in
    /// tests of a backend that reads neither.
    const platform::wayland::Registry* registry;
};

class Backend {
public:
    virtual ~Backend() = default;

    /// What `svc.compositor.name` reports.
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;
    /// Connects, fills `items` with the first snapshot and keeps them up to date, and returns the
    /// capabilities of its own: what the globals give every backend is added after. Throws
    /// `core::Error` with the reason when it can't. `wayland` is by value: a coroutine keeps a
    /// reference parameter as a reference, to what a caller may have left by the first suspend.
    [[nodiscard]] virtual core::Task<Caps> start(Wayland wayland, Items& items,
                                                 std::stop_token stop) = 0;
    /// The bar's outputs or their connector names changed.
    virtual void outputs_changed() = 0;
    /// Starts `command`, which the backend's capabilities cover, and returns at once. An error
    /// means it can't be started (no request for it, no socket); one that comes later is logged.
    [[nodiscard]] virtual std::expected<void, std::string> run(const Command& command) = 0;
    /// Disconnects; the lists stay as they were.
    virtual void stop() = 0;
};

/// The backend of a compositor Lunebar has none for, until one is chosen: it never starts, so no
/// capability holds.
class NoBackend final : public Backend {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "none"; }
    [[nodiscard]] core::Task<Caps> start(Wayland wayland, Items& items,
                                         std::stop_token stop) override;
    void outputs_changed() override {}
    [[nodiscard]] std::expected<void, std::string> run(const Command& command) override;
    void stop() override {}
};

} // namespace lunebar::services::compositor
