#pragma once

#include "lunebar/core/process.hpp"
#include "lunebar/core/scheduler.hpp"

#include <chrono>
#include <functional>
#include <memory>
#include <vector>

namespace lunebar::testing {

/// Deterministic fake `core::ProcessExecutor` for unit tests without spawning real OS processes.
class FakeProcessExecutor final : public core::ProcessExecutor {
public:
    struct RunPlan {
        std::chrono::milliseconds delay{0};
        core::ProcessOutput output;
    };

    using RunHandler = std::move_only_function<RunPlan(const core::ProcessSpec&)>;
    using SpawnHandler = std::move_only_function<std::unique_ptr<core::ProcessStream>(
        const core::ProcessSpec&, core::ProcessCallbacks)>;

    explicit FakeProcessExecutor(core::Scheduler& scheduler) noexcept : scheduler_(scheduler) {}

    void on_run(RunHandler handler) { run_handler_ = std::move(handler); }
    void on_spawn(SpawnHandler handler) { spawn_handler_ = std::move(handler); }

    [[nodiscard]] const std::vector<core::ProcessSpec>& recorded_specs() const noexcept {
        return recorded_;
    }

    [[nodiscard]] core::Task<core::ProcessOutput>
    run(core::ProcessSpec spec, std::chrono::milliseconds timeout, std::stop_token stop) override;

    [[nodiscard]] std::unique_ptr<core::ProcessStream>
    spawn(const core::ProcessSpec& spec, core::ProcessCallbacks callbacks) override;

    void spawn_detached(const std::vector<std::string>& argv) override {
        detached_.push_back(argv);
    }

    [[nodiscard]] const std::vector<std::vector<std::string>>& detached() const noexcept {
        return detached_;
    }

private:
    std::vector<std::vector<std::string>> detached_;
    core::Scheduler& scheduler_;
    RunHandler run_handler_;
    SpawnHandler spawn_handler_;
    std::vector<core::ProcessSpec> recorded_;
};

} // namespace lunebar::testing
