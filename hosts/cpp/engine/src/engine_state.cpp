#include "engine_state.hpp"

#include "lunebar/core/assert.hpp"

#include "convert.hpp"
#include "errors.hpp"

namespace lunebar::engine {

using contract::Uncaught;

void EngineState::begin_entry() {
    LUNEBAR_PRE(!host_.is_running(), "an entry into JS cannot start inside another");
    host_.set_running(true);
    deadline_ = std::chrono::steady_clock::now() + options_.entry_limit;
}

void EngineState::end_entry() noexcept {
    deadline_.reset();
    host_.set_running(false);
}

bool EngineState::interrupted() const noexcept {
    return deadline_ && std::chrono::steady_clock::now() > *deadline_;
}

void EngineState::settle() {
    do {
        drain_jobs();
    } while (run_queued());
}

void EngineState::drain_jobs() {
    JSRuntime* runtime = JS_GetRuntime(ctx_);
    for (;;) {
        JSContext* job_ctx = nullptr;
        const int status = JS_ExecutePendingJob(runtime, &job_ctx);
        if (status == 0) {
            return;
        }
        if (status < 0) {
            host_.report(Uncaught::Job, take_exception(job_ctx));
        }
    }
}

bool EngineState::run_queued() {
    bool any = false;
    while (auto delivery = host_.next_queued()) {
        any = true;
        call_dispatch(std::move(*delivery));
    }
    return any;
}

void EngineState::call_dispatch(contract::Delivery delivery) {
    if (dispatch_.empty()) {
        return;
    }
    // Held for the call: the callback may replace the saved function or shut the engine down.
    const JsRef function = JsRef::duplicate(ctx_, dispatch_.get());
    try {
        const JsRef callback(ctx_, JS_NewInt64(ctx_, delivery.callback));
        const JsRef kind(ctx_, JS_NewStringLen(ctx_, delivery.kind.data(), delivery.kind.size()));
        if (callback.is_exception() || kind.is_exception()) {
            host_.report(Uncaught::Callback, take_exception(ctx_));
            return;
        }
        const JsRef payload = to_js(ctx_, delivery.payload);
        JSValueConst arguments[] = {callback.get(), kind.get(), payload.get()};
        const JsRef result(ctx_, JS_Call(ctx_, function.get(), JS_UNDEFINED, 3, arguments));
        if (result.is_exception()) {
            host_.report(Uncaught::Callback, take_exception(ctx_));
        }
    } catch (const core::Error& error) {
        host_.report(Uncaught::Callback, contract::JsError::plain(error.what()));
    }
}

void EngineState::save_dispatch(JSValueConst function) {
    dispatch_ = JsRef::duplicate(ctx_, function);
}

void EngineState::track_rejection(JSValueConst promise, JSValueConst reason, bool handled) {
    if (handled) {
        forget_rejection(promise);
        return;
    }
    // Computed before the list changes: reading the reason runs JS, which may reject another
    // promise.
    auto error = error_of(ctx_, reason);
    unhandled_.push_back({JsRef::duplicate(ctx_, promise), std::move(error)});
}

void EngineState::forget_rejection(JSValueConst promise) {
    std::erase_if(unhandled_, [&](const Unhandled& entry) {
        return JS_VALUE_GET_PTR(entry.promise.get()) == JS_VALUE_GET_PTR(promise);
    });
}

void EngineState::report_unhandled() {
    // The promises go first: the report callback must not run with live references into the
    // context.
    std::vector<contract::JsError> errors;
    for (auto& entry : std::exchange(unhandled_, {})) {
        errors.push_back(std::move(entry.error));
    }
    for (auto& error : errors) {
        host_.report(Uncaught::Rejection, std::move(error));
    }
}

void EngineState::shutdown() noexcept {
    dispatch_.reset();
    unhandled_.clear();
    host_.clear_queue();
}

} // namespace lunebar::engine
