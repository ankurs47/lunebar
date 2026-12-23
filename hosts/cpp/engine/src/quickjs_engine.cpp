#include "lunebar/engine/quickjs_engine.hpp"

#include "lunebar/core/assert.hpp"

#include "engine_state.hpp"
#include "errors.hpp"
#include "host_object.hpp"
#include "modules.hpp"
#include "runtime.hpp"

#include <format>
#include <string>

namespace lunebar::engine {

namespace {

// How deep JS may recurse: QuickJS's 1 MB default overflows on a chain of 1000 derives
// (tools/bench/signals.js). JS runs on the main thread, whose stack is 8 MB.
constexpr std::size_t kMaxStack = std::size_t{4} * 1024 * 1024;

// Marks the host as running JS for the guard's life, so a throw out of a host function leaves
// neither the mark nor the clock set (the next entry would queue its deliveries forever).
class EntryGuard {
public:
    explicit EntryGuard(EngineState& state) : state_(state) { state_.begin_entry(); }
    ~EntryGuard() { state_.end_entry(); }
    EntryGuard(const EntryGuard&) = delete;
    EntryGuard& operator=(const EntryGuard&) = delete;

private:
    EngineState& state_;
};

int interrupt(JSContext* /*unused*/, void* opaque) noexcept {
    return static_cast<EngineState*>(opaque)->interrupted() ? 1 : 0;
}

void track_rejection(JSContext* /*unused*/, JSValueConst promise, JSValueConst reason, bool handled,
                     void* opaque) noexcept {
    try {
        static_cast<EngineState*>(opaque)->track_rejection(promise, reason, handled);
    } catch (...) { // NOLINT(bugprone-empty-catch)
        // This is a noexcept C callback with nowhere to report to: out of memory while noting a
        // rejection leaves it unreported.
    }
}

class QuickJsEngine final : public contract::Engine {
public:
    QuickJsEngine(contract::EngineHost& host, EngineOptions options) : state_(host, options) {
        state_.attach(runtime_.context());
        JS_SetMaxStackSize(runtime_.get(), kMaxStack);
        JS_SetInterruptHandler(runtime_.get(), interrupt, &state_);
        JS_SetHostPromiseRejectionTracker(runtime_.get(), engine::track_rejection, &state_);
        install_module_loader(runtime_.get(), state_);
        install_host_object(state_, host.take_functions());
    }

    // The saved function and tracked promises go before the context they belong to.
    ~QuickJsEngine() override {
        LUNEBAR_PRE(
            !state_.host().is_running(),
            "the engine must not be destroyed while JS runs: defer it with Scheduler::post");
        shutdown();
    }

    QuickJsEngine(const QuickJsEngine&) = delete;
    QuickJsEngine& operator=(const QuickJsEngine&) = delete;

    std::expected<void, contract::JsError> import(std::string_view specifier) override {
        std::expected<void, contract::JsError> result;
        JsRef promise;
        enter(
            [&] {
                auto started = start_import(std::string(specifier));
                if (started) {
                    promise = std::move(*started);
                } else {
                    result = std::unexpected(std::move(started.error()));
                }
            },
            [&] {
                if (!promise.empty()) {
                    result = import_result(promise);
                    promise.reset(); // no live reference outlives the entry
                }
            });
        return result;
    }

    void dispatch(contract::Delivery delivery) override {
        enter([&] { state_.call_dispatch(std::move(delivery)); });
    }

    [[nodiscard]] contract::MemoryStats memory() const override {
        JSMemoryUsage usage;
        JS_ComputeMemoryUsage(runtime_.get(), &usage);
        return {usage.memory_used_size, usage.obj_count,   usage.str_count,
                usage.js_func_count,    usage.shape_count, usage.atom_count};
    }

    void shutdown() override { state_.shutdown(); }

private:
    // One entry into JS: `body`, then jobs and queued deliveries until both are empty, then
    // `settled` (which sees the entry's outcome), then the rejections still unhandled. Nested
    // entries cannot happen: deliveries during JS are queued.
    template <typename Body, typename Settled = decltype([] {})>
    void enter(Body&& body, Settled&& settled = {}) {
        {
            const EntryGuard entering(state_);
            body();
            state_.settle();
            settled();
        }
        state_.report_unhandled();
    }

    // The evaluation promise of module `specifier`, or why it could not be started.
    std::expected<JsRef, contract::JsError> start_import(const std::string& specifier) {
        auto* ctx = runtime_.context();
        JsRef promise(ctx, JS_LoadModule(ctx, "", specifier.c_str(), JS_UNDEFINED));
        if (promise.is_exception()) {
            return std::unexpected(take_exception(ctx));
        }
        return promise;
    }

    // The import's outcome at the end of the entry: a rejected evaluation is the error. It is
    // returned, so not reported again as an unhandled rejection.
    std::expected<void, contract::JsError> import_result(const JsRef& promise) {
        auto* ctx = runtime_.context();
        if (JS_PromiseState(ctx, promise.get()) != JS_PROMISE_REJECTED) {
            return {};
        }
        state_.forget_rejection(promise.get());
        const JsRef reason(ctx, JS_PromiseResult(ctx, promise.get()));
        return std::unexpected(error_of(ctx, reason.get()));
    }

    // Declared first, so destroyed last: the context's finalizers still see it.
    EngineState state_;
    Runtime runtime_;
};

} // namespace

std::unique_ptr<contract::Engine> make_quickjs_engine(contract::EngineHost& host,
                                                      EngineOptions options) {
    return std::make_unique<QuickJsEngine>(host, options);
}

std::string_view quickjs_version() noexcept {
    // The running library's, not the headers' it was built with: bytecode follows the library.
    return JS_GetVersion();
}

} // namespace lunebar::engine
