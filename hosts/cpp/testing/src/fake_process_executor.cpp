#include "lunebar/testing/fake_process_executor.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/task.hpp"

namespace lunebar::testing {

namespace {

core::Task<core::ProcessOutput>
run_planned(core::Scheduler& scheduler, FakeProcessExecutor::RunPlan plan, std::stop_token stop) {
    if (plan.delay.count() > 0) {
        co_await core::sleep_for(scheduler, plan.delay, std::move(stop));
    }
    co_return std::move(plan.output);
}

} // namespace

core::Task<core::ProcessOutput> FakeProcessExecutor::run(const core::ProcessSpec& spec,
                                                         std::chrono::milliseconds timeout,
                                                         std::stop_token stop) {
    recorded_.push_back(spec);
    if (!run_handler_) {
        throw core::Error::failed("FakeProcessExecutor: no run handler configured");
    }
    const RunPlan plan = run_handler_(spec);
    co_return co_await core::within(scheduler_, timeout, std::move(stop),
                                    [&sched = scheduler_, plan](std::stop_token child_stop) {
                                        return run_planned(sched, plan, std::move(child_stop));
                                    });
}

std::unique_ptr<core::ProcessStream> FakeProcessExecutor::spawn(const core::ProcessSpec& spec,
                                                                core::ProcessCallbacks callbacks) {
    recorded_.push_back(spec);
    if (!spawn_handler_) {
        throw core::Error::failed("FakeProcessExecutor: no spawn handler configured");
    }
    return spawn_handler_(spec, std::move(callbacks));
}

} // namespace lunebar::testing
