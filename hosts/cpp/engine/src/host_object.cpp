#include "host_object.hpp"

#include "lunebar/core/error.hpp"

#include "convert.hpp"
#include "errors.hpp"

#include <format>
#include <memory>
#include <span>
#include <tuple>

namespace lunebar::engine {

namespace {

using contract::HostError;

struct HostBinding {
    std::string name;
    contract::HostFn fn;
    EngineState* state;
};

std::vector<contract::Value> arguments_of(JSContext* ctx, const HostBinding& binding, int argc,
                                          JSValueConst* argv) {
    std::vector<contract::Value> values;
    try {
        for (const JSValueConst argument : std::span(argv, static_cast<std::size_t>(argc))) {
            values.push_back(from_js(ctx, argument));
        }
    } catch (const core::Error& error) {
        throw HostError::invalid(std::format("{}: {}", binding.name, error.what()));
    }
    return values;
}

JSValue invoke(JSContext* ctx, HostBinding& binding, int argc, JSValueConst* argv) {
    const auto values = arguments_of(ctx, binding, argc, argv);
    auto result = binding.fn(values);
    // GTK may have emitted signals during the call; they run before it returns. Not `settle`:
    // promise jobs wait for the entry's end, as in any JS turn.
    binding.state->run_queued();
    return to_js(ctx, result).release();
}

// A wrong argument names the function it was passed to; other errors say what failed themselves.
HostError in_function(const HostError& error, const std::string& function) {
    const auto prefix = function + ": ";
    if (error.kind() != contract::HostErrorKind::Invalid ||
        std::string_view(error.what()).starts_with(prefix)) {
        return error;
    }
    return HostError::invalid(prefix + error.what(), error.reason());
}

JSValue call_host_function(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv,
                           int /*unused*/, void* opaque) noexcept {
    auto& binding = *static_cast<HostBinding*>(opaque);
    try {
        return invoke(ctx, binding, argc, argv);
    } catch (const HostError& error) {
        return throw_host_error(ctx, in_function(error, binding.name));
    } catch (const core::Error& error) {
        return throw_host_error(ctx, HostError::from_core(error));
    } catch (const std::exception& error) {
        return throw_named(ctx, "Error", error.what());
    } catch (...) {
        return throw_named(ctx, "Error", "unknown host error");
    }
}

void free_binding(void* opaque) noexcept {
    delete static_cast<HostBinding*>(opaque);
}

void set_function(JSContext* ctx, JSValueConst host, const std::string& name, JSValue function) {
    if (JS_IsException(function) || JS_SetPropertyStr(ctx, host, name.c_str(), function) < 0) {
        throw core::Error::failed(std::format("the JS engine could not install {}", name));
    }
}

void install_host_function(EngineState& state, JSValueConst host, contract::NamedHostFn named) {
    auto* ctx = state.context();
    auto binding =
        std::make_unique<HostBinding>(std::move(named.name), std::move(named.fn), &state);
    const std::string name = binding->name;
    const JSValue function =
        JS_NewCClosure(ctx, call_host_function, name.c_str(), free_binding, 0, 0, binding.get());
    // The closure owns the binding once it exists, even when installing it then fails.
    if (!JS_IsException(function)) {
        std::ignore = binding.release();
    }
    set_function(ctx, host, name, function);
}

JSValue set_dispatch(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int /*unused*/,
                     void* opaque) noexcept {
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return throw_named(ctx, "TypeError", "set_dispatch: expected a function");
    }
    static_cast<EngineState*>(opaque)->save_dispatch(argv[0]);
    return JS_UNDEFINED;
}

JSValue collect_garbage(JSContext* ctx, JSValueConst, int /*unused*/, JSValueConst*, int /*unused*/,
                        void* /*unused*/) noexcept {
    JS_RunGC(JS_GetRuntime(ctx));
    return JS_UNDEFINED;
}

} // namespace

void install_host_object(EngineState& state, std::vector<contract::NamedHostFn> functions) {
    auto* ctx = state.context();
    const JsRef host(ctx, JS_NewObject(ctx));
    for (auto& named : functions) {
        install_host_function(state, host.get(), std::move(named));
    }
    set_function(ctx, host.get(), "set_dispatch",
                 JS_NewCClosure(ctx, set_dispatch, "set_dispatch", nullptr, 1, 0, &state));
    set_function(ctx, host.get(), "gc",
                 JS_NewCClosure(ctx, collect_garbage, "gc", nullptr, 0, 0, nullptr));
    const JsRef global(ctx, JS_GetGlobalObject(ctx));
    if (JS_SetPropertyStr(ctx, global.get(), "__host", JS_DupValue(ctx, host.get())) < 0) {
        throw core::Error::failed("the JS engine could not install __host");
    }
}

} // namespace lunebar::engine
