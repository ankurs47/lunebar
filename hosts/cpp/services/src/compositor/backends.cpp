#include "lunebar/core/error.hpp"
#include "lunebar/services/compositor/backend.hpp"
#include "lunebar/services/compositor/fake.hpp"

#include <format>

namespace lunebar::services::compositor {

core::Task<Caps> NoBackend::start(const Wayland& /*wayland*/, Items& /*items*/,
                                  std::stop_token /*stop*/) {
    throw core::Error::failed("no backend for this compositor");
    co_return Caps();
}

std::expected<void, std::string> NoBackend::run(const Command& command) {
    return std::unexpected(std::format("{}: no compositor backend", command.name()));
}

core::Task<Caps> FakeBackend::start(const Wayland& /*wayland*/, Items& /*items*/,
                                    std::stop_token /*stop*/) {
    co_return Caps();
}

std::expected<void, std::string> FakeBackend::run(const Command& command) {
    commands_.push_back(command);
    return {};
}

} // namespace lunebar::services::compositor
