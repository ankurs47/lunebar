#include "lunebar/app/app_handlers.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/bars.hpp"

#include <algorithm>
#include <ranges>

namespace lunebar::app {

using contract::HostError;
using contract::Value;

namespace {

/// Where a runtime's `BarProvider` listens. Freeing the handle stops the app telling it.
class BarsSubscription final : public contract::Resource {
public:
    BarsSubscription(std::weak_ptr<Runtime> runtime,
                     std::shared_ptr<contract::bindings::EventEmitter> listener) noexcept
        : runtime_(std::move(runtime)), listener_(std::move(listener)) {}

    ~BarsSubscription() override {
        if (const auto runtime = runtime_.lock(); runtime && runtime->bars == listener_) {
            runtime->bars.reset();
        }
    }

    [[nodiscard]] std::string_view kind() const noexcept override { return "subscriptions"; }

private:
    std::weak_ptr<Runtime> runtime_;
    std::shared_ptr<contract::bindings::EventEmitter> listener_;
};

} // namespace

std::optional<AppHandlers::Caller> AppHandlers::caller() const {
    auto runtime = runtime_.lock();
    if (!runtime || app_alive_.expired()) {
        return std::nullopt;
    }
    const auto role = app_.role_of(*runtime);
    if (!role) {
        return std::nullopt;
    }
    return Caller{std::move(runtime), *role};
}

std::shared_ptr<Runtime> AppHandlers::active_runtime() const {
    auto found = caller();
    return found && found->role == Role::Active ? std::move(found->runtime) : nullptr;
}

Value AppHandlers::set_bars(std::span<const Value> placements) {
    if (!active_runtime()) {
        return Value();
    }
    const auto parsed = placements | std::views::transform(ui::placement_from_value) |
                        std::ranges::to<std::vector>();
    app_.place(parsed);
    return Value();
}

Value AppHandlers::set_content(std::string key, std::uint32_t widget) {
    if (const auto runtime = active_runtime()) {
        app_.set_content(key, runtime->bridge->widget(widget));
    }
    return Value();
}

Value AppHandlers::set_styles(const Value& options) {
    const auto found = caller();
    if (!found) {
        return Value();
    }
    found->runtime->styles =
        StyleChoice{.theme = std::string(options.get("theme").as_str().value_or("default")),
                    .base_style = options.get("base_style").as_bool().value_or(true)};
    if (found->role == Role::Active) {
        app_.apply_styles(*found->runtime);
    }
    return Value();
}

Value AppHandlers::config_loaded(std::string /*name*/, const Value& options) {
    if (const auto found = caller()) {
        std::optional<std::string> error;
        if (const auto text = options.get("error").as_str()) {
            error = std::string(*text);
        }
        app_.config_loaded(*found->runtime, found->role,
                           options.get("notify_errors").as_bool().value_or(true), error);
    }
    return Value();
}

Value AppHandlers::config_failed(std::string message) {
    if (const auto found = caller()) {
        app_.config_failed(*found->runtime, found->role, message);
    }
    return Value();
}

Value AppHandlers::is_reload() {
    const auto found = caller();
    return Value(found && found->role == Role::Pending);
}

std::unique_ptr<contract::Resource>
AppHandlers::place_bars(contract::bindings::EventEmitter events) {
    const auto found = caller();
    if (!found) {
        throw HostError::failed("place_bars: the runtime has shut down");
    }
    auto listener = std::make_shared<contract::bindings::EventEmitter>(std::move(events));
    found->runtime->bars = listener;
    if (found->role == Role::Active) {
        app_.send_outputs();
    }
    return std::make_unique<BarsSubscription>(found->runtime, std::move(listener));
}

} // namespace lunebar::app
