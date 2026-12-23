#include "lunebar/services/arguments.hpp"

#include "lunebar/contract/host_error.hpp"

#include <format>

namespace lunebar::services {

std::string id_argument(std::string_view service, std::string_view method,
                        std::span<const contract::Value> args, std::size_t at) {
    const auto id = at < args.size() ? args[at].as_str() : std::nullopt;
    if (!id) {
        throw contract::HostError::invalid(
            std::format("{}: {}: argument {} must be an id", service, method, at + 1));
    }
    return std::string(*id);
}

} // namespace lunebar::services
