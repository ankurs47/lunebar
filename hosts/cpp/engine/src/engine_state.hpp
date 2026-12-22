#pragma once

#include "lunebar/contract/engine_host.hpp"
#include "lunebar/engine/quickjs_engine.hpp"

#include "js_ref.hpp"

#include <chrono>
#include <optional>
#include <vector>

namespace lunebar::engine {

/// What the C callbacks of one engine share: the host, the saved `dispatch` function, the promises
/// rejected with no handler yet and the running entry's deadline. Every JS reference it holds must
/// be released (`shutdown`) before the context.
class EngineState {
public:
    EngineState(contract::EngineHost& host, EngineOptions options) noexcept
        : host_(host), options_(options) {}

    void attach(JSContext* ctx) noexcept { ctx_ = ctx; }
    [[nodiscard]] JSContext* context() const noexcept { return ctx_; }
    [[nodiscard]] contract::EngineHost& host() noexcept { return host_; }

    /// Marks the host as running JS and starts the entry's clock.
    void begin_entry();
    /// Clears the running mark and the clock; run when an entry ends however it ends.
    void end_entry() noexcept;
    [[nodiscard]] bool interrupted() const noexcept;

    /// Runs promise jobs and queued deliveries until both are empty.
    void settle();
    void drain_jobs();
    /// Runs the deliveries queued while JS ran; whether there were any.
    bool run_queued();
    void call_dispatch(contract::Delivery delivery);
    void save_dispatch(JSValueConst function);

    void track_rejection(JSValueConst promise, JSValueConst reason, bool handled);
    /// Forgets a rejected promise whose error was returned to the caller instead.
    void forget_rejection(JSValueConst promise);
    void report_unhandled();

    /// Frees the saved function and the tracked promises and drops queued deliveries.
    void shutdown() noexcept;

private:
    struct Unhandled {
        JsRef promise;
        contract::JsError error;
    };

    contract::EngineHost& host_;
    EngineOptions options_;
    JSContext* ctx_ = nullptr;
    JsRef dispatch_;
    std::vector<Unhandled> unhandled_;
    std::optional<std::chrono::steady_clock::time_point> deadline_;
};

} // namespace lunebar::engine
