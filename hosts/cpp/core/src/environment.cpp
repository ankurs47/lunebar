#include "lunebar/core/environment.hpp"

#include <cstdlib>

namespace lunebar::core {

Environment process_environment() {
    return [](std::string_view name) -> std::optional<std::string> {
        const auto* const value = std::getenv(std::string(name).c_str());
        return value != nullptr ? std::optional<std::string>(value) : std::nullopt;
    };
}

} // namespace lunebar::core
