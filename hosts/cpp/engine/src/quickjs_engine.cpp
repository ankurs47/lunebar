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
constexpr std::size_t kMaxStack = 4U * 1024U * 1024U;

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

int interrupt(JSContext*, void* opaque) noexcept {
    return static_cast<EngineState*>(opaque)->interrupted() ? 1 : 0;
}

void track_rejection(JSContext*, JSValueConst promise, JSValueConst reason, bool handled,
                     void* opaque) noexcept {
    try {
        static_cast<EngineState*>(opaque)->track_rejection(promise, reason, handled);
    } catch (...) {
        // Out of memory while noting a rejection: it goes unreported.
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
        enter([&] { result = import_module(std::string(specifier)); });
        return result;
    }

    void dispatch(contract::Delivery delivery) override {
        enter([&] { state_.call_dispatch(std::move(delivery)); });
    }

    contract::MemoryStats memory() const override {
        JSMemoryUsage usage;
        JS_ComputeMemoryUsage(runtime_.get(), &usage);
        return {usage.memory_used_size, usage.obj_count,   usage.str_count,
                usage.js_func_count,    usage.shape_count, usage.atom_count};
    }

    void shutdown() override { state_.shutdown(); }

private:
    // One entry into JS: `body`, then jobs and queued deliveries until both are empty, then the
    // rejections still unhandled. Nested entries cannot happen: deliveries during JS are queued.
    template <typename Body> void enter(Body&& body) {
        {
            const EntryGuard entering(state_);
            body();
            state_.settle();
        }
        state_.report_unhandled();
    }

    std::expected<void, contract::JsError> import_module(const std::string& specifier) {
        auto* ctx = runtime_.context();
        const JsRef promise(ctx, JS_LoadModule(ctx, "", specifier.c_str(), JS_UNDEFINED));
        if (promise.is_exception()) {
            return std::unexpected(take_exception(ctx));
        }
        state_.drain_jobs();
        if (JS_PromiseState(ctx, promise.get()) != JS_PROMISE_REJECTED) {
            return {};
        }
        // Returned as the error, so not reported again as an unhandled rejection.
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
    static const std::string version =
        std::format("{}.{}.{}", QJS_VERSION_MAJOR, QJS_VERSION_MINOR, QJS_VERSION_PATCH);
    return version;
}

} // namespace lunebar::engine
