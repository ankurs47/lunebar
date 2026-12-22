#include "modules.hpp"

#include "errors.hpp"

#include <string>

namespace lunebar::engine {

namespace {

EngineState& state_of(void* opaque) noexcept {
    return *static_cast<EngineState*>(opaque);
}

char* normalize(JSContext* ctx, const char* base, const char* name, void* opaque) noexcept {
    try {
        const auto resolved = state_of(opaque).host().modules().resolve(base, name);
        if (!resolved) {
            (void)throw_named(ctx, "Error", resolved.error().what());
            return nullptr;
        }
        return js_strndup(ctx, resolved->data(), resolved->size());
    } catch (const std::exception& error) {
        (void)throw_named(ctx, "Error", error.what());
        return nullptr;
    }
}

// The module `name` compiled from its source, not yet evaluated.
JSModuleDef* compile(JSContext* ctx, const char* name, const std::string& source) {
    const JsRef compiled(ctx, JS_Eval(ctx, source.c_str(), source.size(), name,
                                      JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY));
    if (compiled.is_exception()) {
        return nullptr;
    }
    return static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(compiled.get()));
}

JSModuleDef* load(JSContext* ctx, const char* name, void* opaque) noexcept {
    try {
        const auto source = state_of(opaque).host().modules().load(name);
        if (!source) {
            (void)throw_named(ctx, "Error", source.error().what());
            return nullptr;
        }
        return compile(ctx, name, *source);
    } catch (const std::exception& error) {
        (void)throw_named(ctx, "Error", error.what());
        return nullptr;
    }
}

} // namespace

void install_module_loader(JSRuntime* runtime, EngineState& state) {
    JS_SetModuleLoaderFunc(runtime, normalize, load, &state);
}

} // namespace lunebar::engine
