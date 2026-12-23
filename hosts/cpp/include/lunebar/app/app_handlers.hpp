#pragma once

#include "lunebar/app/app.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"

#include <memory>

namespace lunebar::app {

/// The app's host functions for one runtime: what `boot.js` and `BarProvider` tell the app.
/// Argument parsing is generated from `contract/host.json`; the runtime's role decides what a call
/// does. Held by the runtime's bridge, so it lives as long as the runtime can call it.
class AppHandlers final : public contract::bindings::app::Handlers {
public:
    /// `app_alive` is `App::lifetime()`: a runtime's bridge may outlive the app (its engine is
    /// destroyed after the JS entry that shut it down), and what it still calls then does nothing.
    AppHandlers(App& app, std::weak_ptr<const bool> app_alive, std::weak_ptr<Runtime> runtime)
        : app_(app), app_alive_(std::move(app_alive)), runtime_(std::move(runtime)) {}

    contract::Value set_bars(std::span<const contract::Value> placements) override;
    contract::Value set_content(std::string key, std::uint32_t widget) override;
    contract::Value set_styles(const contract::Value& options) override;
    contract::Value config_loaded(std::string name, const contract::Value& options) override;
    contract::Value config_failed(std::string message) override;
    contract::Value is_reload() override;
    std::unique_ptr<contract::Resource>
    place_bars(contract::bindings::EventEmitter events) override;

private:
    /// The runtime these calls come from, and its role.
    struct Caller {
        std::shared_ptr<Runtime> runtime;
        Role role;
    };
    /// None for a runtime that was shut down: what it still calls does nothing.
    [[nodiscard]] std::optional<Caller> caller() const;
    /// The runtime, when it is the active one: only that one may touch the bars.
    [[nodiscard]] std::shared_ptr<Runtime> active_runtime() const;

    App& app_;
    std::weak_ptr<const bool> app_alive_;
    std::weak_ptr<Runtime> runtime_;
};

} // namespace lunebar::app
