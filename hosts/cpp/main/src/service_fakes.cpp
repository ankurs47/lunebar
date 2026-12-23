#include "service_fakes.hpp"

#include "lunebar/contract/host_error.hpp"

#include <format>

namespace lunebar::app {

using contract::HostError;
using contract::Value;

void ServiceFake::set_on_follow(const Value& /*snapshot*/) {
    throw HostError::invalid("it has no on_follow option");
}

void ServiceFakes::add(std::string name, std::unique_ptr<ServiceFake> fake) {
    fakes_.insert_or_assign(std::move(name), std::move(fake));
}

ServiceFake* ServiceFakes::find(std::string_view name) {
    const auto found = fakes_.find(name);
    return found != fakes_.end() ? found->second.get() : nullptr;
}

Value ServiceFakes::fake_service(std::string_view name, const Value& snapshot,
                                 const Value& options) {
    auto* const fake = find(name);
    if (fake == nullptr) {
        throw HostError::invalid(std::format("no fake service '{}'", name));
    }
    if (!options.get("on_follow").as_bool().value_or(false)) {
        fake->set(snapshot);
        return {};
    }
    try {
        fake->set_on_follow(snapshot);
    } catch (const HostError&) {
        throw HostError::invalid(std::format("'{}' has no on_follow option", name));
    }
    return {};
}

Value ServiceFakes::requests(std::string_view name) {
    auto* const fake = find(name);
    if (fake == nullptr) {
        throw HostError::invalid(std::format("no fake requests for '{}'", name));
    }
    return fake->take_requests();
}

Value ServiceFakes::following(std::string_view name) {
    auto* const fake = find(name);
    if (fake == nullptr) {
        throw HostError::invalid(std::format("no fake following for '{}'", name));
    }
    return fake->following();
}

} // namespace lunebar::app
