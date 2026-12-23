#include "lunebar/services/power/snapshot.hpp"

namespace lunebar::services::power {

std::string_view FakeBackend::name_of(Action action) noexcept {
    switch (action) {
    case Action::Lock:
        return "lock";
    case Action::Suspend:
        return "suspend";
    case Action::Hibernate:
        return "hibernate";
    case Action::Reboot:
        return "reboot";
    case Action::PowerOff:
        return "power_off";
    }
    return "";
}

Write FakeBackend::set_profile(std::string profile) {
    record(profile);
    update([&](Snapshot& snapshot) { snapshot.profile = std::move(profile); });
    return nothing_sent();
}

void FakeBackend::stay_awake(bool on) {
    record(on ? "stay_awake on" : "stay_awake off");
    update([on](Snapshot& snapshot) { snapshot.stay_awake = on; });
}

Write FakeBackend::act(Action action) {
    record(std::string(name_of(action)));
    return nothing_sent();
}

} // namespace lunebar::services::power
