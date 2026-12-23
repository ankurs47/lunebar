#include "lunebar/services/power/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/power/daemons.hpp"

#include <algorithm>
#include <format>
#include <ranges>

namespace lunebar::services::power {

using contract::HostError;
using contract::Value;

namespace {

std::optional<Action> action_of(std::string_view method) {
    constexpr std::array<std::pair<std::string_view, Action>, 5> actions{
        {{"lock", Action::Lock},
         {"suspend", Action::Suspend},
         {"hibernate", Action::Hibernate},
         {"reboot", Action::Reboot},
         {"power_off", Action::PowerOff}}};
    const auto* const found =
        std::ranges::find(actions, method, &decltype(actions)::value_type::first);
    return found == actions.end() ? std::nullopt : std::optional(found->second);
}

Value text(const std::optional<std::string>& value) {
    return value ? Value(*value) : Value();
}

// The fields' values in the table's order.
std::vector<Value> values_of(const Snapshot& snapshot) {
    const auto& can = snapshot.can;
    contract::ValueArray profiles;
    for (const auto& profile : snapshot.profiles) {
        profiles.emplace_back(profile);
    }
    return {Value(snapshot.logind),
            text(snapshot.profile),
            Value::array(std::move(profiles)),
            text(snapshot.degraded),
            Value::object({{"suspend", Value(can.suspend)},
                           {"hibernate", Value(can.hibernate)},
                           {"reboot", Value(can.reboot)},
                           {"power_off", Value(can.power_off)}}),
            Value(snapshot.stay_awake)};
}

} // namespace

std::shared_ptr<PowerService> PowerService::make(core::Scheduler& scheduler,
                                                 std::shared_ptr<Backend> backend) {
    const std::shared_ptr<PowerService> service(new PowerService());
    service->backend_ = backend;
    service->backed_ = Backed<Snapshot, bool>::make(
        scheduler, contract::services::tables::kPower, std::move(backend),
        [](const Feeds& feeds) { return feeds.running("power"); }, values_of);
    // Each coalesced write asks the current backend for the profile.
    service->setter_ = Setter::make(
        "power", [weak = std::weak_ptr(service)](const std::string&, const Value& value) -> Write {
            const auto self = weak.lock();
            return self ? self->backend_->set_profile(std::string(value.as_str().value_or("")))
                        : nothing_sent();
        });
    return service;
}

void PowerService::use_backend(std::shared_ptr<Backend> backend) {
    backend_ = backend;
    backed_->use_backend(std::move(backend));
}

core::Task<Value> PowerService::call_async(std::string method, contract::ValueArray /*args*/,
                                           std::stop_token /*stop*/) {
    const auto action = action_of(method);
    if (!action) {
        throw HostError::invalid(std::format("power: no async method '{}'", method));
    }
    if (!backend_->snapshot().logind) {
        throw HostError::invalid("power: unavailable");
    }
    co_return co_await backed_->run_async(method, "power", backend_->act(*action));
}

void PowerService::write(std::optional<std::string_view> list, const Value& /*id*/,
                         std::string_view field, const Value& value) {
    if (!list && field == "profile") {
        write_profile(value);
    } else if (!list && field == "stay_awake") {
        write_stay_awake(value);
    } else {
        throw HostError::invalid(std::format("power: {} isn't writable", field));
    }
}

void PowerService::write_stay_awake(const Value& value) {
    const auto on = value.as_bool();
    if (!on) {
        throw HostError::invalid("power: stay_awake: true or false");
    }
    if (*on != backend_->snapshot().stay_awake) {
        backend_->stay_awake(*on);
    }
}

void PowerService::write_profile(const Value& value) {
    const auto snapshot = backend_->snapshot();
    // Before the first snapshot (a write that starts the feed), any profile the daemon knows.
    std::vector<std::string> offered = snapshot.profiles;
    if (offered.empty()) {
        offered.assign(kKnownProfiles.begin(), kKnownProfiles.end());
    }
    const auto profile = value.as_str();
    if (!profile || std::ranges::find(offered, *profile) == offered.end()) {
        std::string joined;
        for (const auto& name : offered) {
            joined += (joined.empty() ? "" : ", ") + name;
        }
        throw HostError::invalid(std::format("power: profile: one of [{}]", joined));
    }
    backed_->feeds()->touch("power");
    setter_->write("profile", Value(*profile),
                   snapshot.profile ? Value(*snapshot.profile) : Value());
}

// What holds the session awake: it only remembers the request, until the Wayland idle inhibitor
// that actually keeps the compositor from idling arrives with the Wayland platform.
class RememberedAwake final : public StayAwake {
public:
    [[nodiscard]] bool wanted() const override { return on_; }
    void set(bool on) override { on_ = on; }

private:
    bool on_ = false;
};

ServiceSpec spec(core::Scheduler& scheduler) {
    return {.name = "power",
            .options = {},
            .check = [](std::string_view, const Value&) -> std::expected<void, std::string> {
                return std::unexpected("not an option");
            },
            .lingers = true,
            .make = [&scheduler]() -> std::shared_ptr<Service> {
                return PowerService::make(
                    scheduler,
                    Daemons::make(scheduler, platform::dbus::Bus::system(),
                                  [](const auto&) { return std::make_shared<RememberedAwake>(); }));
            }};
}

} // namespace lunebar::services::power
