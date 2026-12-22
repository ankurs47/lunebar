#include "engine_state.hpp"

#include "convert.hpp"
#include "errors.hpp"

namespace lunebar::engine {

using contract::Uncaught;

void EngineState::begin_entry() {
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
    try {
        const JsRef callback(ctx_, JS_NewInt64(ctx_, delivery.callback));
        const JsRef kind(ctx_, JS_NewStringLen(ctx_, delivery.kind.data(), delivery.kind.size()));
        const JsRef payload = to_js(ctx_, delivery.payload);
        JSValueConst arguments[] = {callback.get(), kind.get(), payload.get()};
        const JsRef result(ctx_, JS_Call(ctx_, dispatch_.get(), JS_UNDEFINED, 3, arguments));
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
    auto rejected = std::exchange(unhandled_, {});
    for (auto& entry : rejected) {
        host_.report(Uncaught::Rejection, std::move(entry.error));
        entry.promise.reset();
    }
}

void EngineState::shutdown() noexcept {
    dispatch_.reset();
    unhandled_.clear();
    host_.clear_queue();
}

} // namespace lunebar::engine
