#pragma once

#include "lunebar/services/compositor/backend.hpp"

#include <vector>

namespace lunebar::services::compositor {

/// A backend for tests and `lunebar --test`: the test sets the lists and capabilities, and reads
/// back the commands JS ran. Never chosen for a bar.
class FakeBackend final : public Backend {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "fake"; }
    [[nodiscard]] core::Task<Caps> start(const Wayland& wayland, Items& items,
                                         std::stop_token stop) override;
    void outputs_changed() override {}
    [[nodiscard]] std::expected<void, std::string> run(const Command& command) override;
    void stop() override {}

    /// The commands run since the last call, oldest first.
    [[nodiscard]] std::vector<Command> take_commands() { return std::exchange(commands_, {}); }

private:
    std::vector<Command> commands_;
};

} // namespace lunebar::services::compositor
