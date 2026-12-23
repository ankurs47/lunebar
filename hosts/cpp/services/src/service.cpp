#include "lunebar/services/service.hpp"

#include "lunebar/contract/host_error.hpp"

#include <format>

namespace lunebar::services {

using contract::HostError;
using contract::Value;

Value Service::call(std::string_view method, std::span<const Value> /*args*/) {
    throw HostError::invalid(std::format("{}: no method '{}'", published()->table().name, method));
}

core::Task<Value> Service::call_async(std::string method, contract::ValueArray /*args*/,
                                      std::stop_token /*stop*/) {
    throw HostError::invalid(
        std::format("{}: no async method '{}'", published()->table().name, method));
    co_return Value();
}

void Service::write(std::optional<std::string_view> /*list*/, const Value& /*id*/,
                    std::string_view field, const Value& /*value*/) {
    throw HostError::invalid(std::format("{} isn't writable", field));
}

std::expected<void, std::string> Service::set_option(std::string_view /*name*/,
                                                     const Value& /*value*/) {
    return std::unexpected("not an option");
}

void Service::reset_option(std::string_view /*name*/) {
}

} // namespace lunebar::services
