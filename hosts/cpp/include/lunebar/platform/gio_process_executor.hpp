#pragma once

#include "lunebar/core/process.hpp"
#include "lunebar/core/scheduler.hpp"

namespace lunebar::platform {

/// `core::ProcessExecutor` on `Gio::Subprocess`: no shell, output read as it arrives. Needs the
/// GLib main loop that `scheduler` runs on.
class GioProcessExecutor final : public core::ProcessExecutor {
public:
    explicit GioProcessExecutor(core::Scheduler& scheduler) noexcept : scheduler_(scheduler) {}

    [[nodiscard]] core::Task<core::ProcessOutput>
    run(core::ProcessSpec spec, std::chrono::milliseconds timeout, std::stop_token stop) override;

    /// Throws `core::Error` for an empty `argv` or a program that cannot start for a reason other
    /// than not being found (that one ends at once with status 127).
    [[nodiscard]] std::unique_ptr<core::ProcessStream>
    spawn(const core::ProcessSpec& spec, core::ProcessCallbacks callbacks) override;

    void spawn_detached(const std::vector<std::string>& argv) override;

private:
    core::Scheduler& scheduler_;
};

} // namespace lunebar::platform
