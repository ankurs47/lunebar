#include "power_fake.hpp"

#include "lunebar/services/power/service.hpp"

namespace lunebar::app {

using contract::Value;
using namespace services::power;

namespace {

std::optional<std::string> text(const Value& value, std::string_view key) {
    const auto found = value.get(key).as_str();
    return found ? std::optional(std::string(*found)) : std::nullopt;
}

} // namespace

Snapshot power_snapshot_of(const Value& value) {
    const auto& can = value.get("can");
    const auto allows = [&](std::string_view name) {
        return can.get(name).as_bool().value_or(true);
    };
    Snapshot snapshot;
    snapshot.logind = value.get("logind").as_bool().value_or(true);
    snapshot.profile = text(value, "profile");
    for (const auto& profile : value.get("profiles").items()) {
        snapshot.profiles.emplace_back(profile.as_str().value_or(""));
    }
    snapshot.degraded = text(value, "degraded");
    snapshot.can = {.suspend = allows("suspend"),
                    .hibernate = allows("hibernate"),
                    .reboot = allows("reboot"),
                    .power_off = allows("power_off")};
    snapshot.stay_awake = value.get("stay_awake").as_bool().value_or(false);
    return snapshot;
}

void PowerFake::set(const Value& snapshot) {
    fake_->set(power_snapshot_of(snapshot));
    if (!std::exchange(installed_, true)) {
        registry_.typed<PowerService>("power")->use_backend(fake_);
    }
}

Value PowerFake::take_requests() {
    contract::ValueArray requests;
    for (auto& request : fake_->take_requests()) {
        requests.emplace_back(std::move(request));
    }
    return Value::array(std::move(requests));
}

Value PowerFake::following() {
    return {fake_->following()};
}

} // namespace lunebar::app
