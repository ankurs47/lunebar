#include "modules.hpp"

#include "errors.hpp"

#include <format>
#include <string>

namespace lunebar::engine {

namespace {

EngineState& state_of(void* opaque) noexcept {
    return *static_cast<EngineState*>(opaque);
}

std::string_view view(const char* text) noexcept {
    return text == nullptr ? std::string_view{} : std::string_view(text);
}
char* normalize(JSContext* ctx, const char* base, const char* name, void* opaque) noexcept {
    try {
        const auto resolved = state_of(opaque).host().modules().resolve(view(base), view(name));
        if (!resolved) {
            (void)throw_named(ctx, "Error", resolved.error().what());
            return nullptr;
        }
        return js_strndup(ctx, resolved->data(), resolved->size());
    } catch (const std::exception& error) {
        (void)throw_named(ctx, "Error", error.what());
        return nullptr;
    } catch (...) {
        (void)throw_named(ctx, "Error", "unknown module error");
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

// The built-in `name`, when it was precompiled.
const contract::EmbeddedFile* precompiled(contract::ModuleLoader& modules, std::string_view name) {
    if (!name.starts_with(contract::kBuiltInPrefix)) {
        return nullptr;
    }
    const auto* file = modules.embedded(name.substr(contract::kBuiltInPrefix.size()));
    return file != nullptr && !file->bytecode.empty() ? file : nullptr;
}

// The module `name` read from bytecode. A library other than the one that wrote it fails here, by
// name and loudly, not as a crash later.
JSModuleDef* read_bytecode(JSContext* ctx, const char* name, std::string_view bytecode) {
    // QuickJS reads bytes as `uint8_t`; the embedded table holds them as text.
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(bytecode.data());
    const JsRef module(ctx, JS_ReadObject(ctx, bytes, bytecode.size(), JS_READ_OBJ_BYTECODE));
    if (module.is_exception() || !JS_IsModule(module.get())) {
        const auto reason = module.is_exception() ? take_exception(ctx).message : "not a module";
        (void)throw_named(ctx, "Error",
                          std::format("can't load the precompiled {}: {}", name, reason));
        return nullptr;
    }
    return static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(module.get()));
}

JSModuleDef* load(JSContext* ctx, const char* name, void* opaque) noexcept {
    try {
        auto& modules = state_of(opaque).host().modules();
        if (name == nullptr) {
            (void)throw_named(ctx, "Error", "a module without a name");
            return nullptr;
        }
        if (const auto* file = precompiled(modules, name)) {
            return read_bytecode(ctx, name, file->bytecode);
        }
        const auto source = modules.load(name);
        if (!source) {
            (void)throw_named(ctx, "Error", source.error().what());
            return nullptr;
        }
        return compile(ctx, name, *source);
    } catch (const std::exception& error) {
        (void)throw_named(ctx, "Error", error.what());
        return nullptr;
    } catch (...) {
        (void)throw_named(ctx, "Error", "unknown module error");
        return nullptr;
    }
}

} // namespace

void install_module_loader(JSRuntime* runtime, EngineState& state) {
    JS_SetModuleLoaderFunc(runtime, normalize, load, &state);
}

} // namespace lunebar::engine
