#include "lunebar/engine/bytecode.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/engine/quickjs_engine.hpp"

#include "engine_state.hpp"
#include "errors.hpp"
#include "modules.hpp"
#include "runtime.hpp"

#include <format>

namespace lunebar::engine {

namespace {

bool is_module(std::string_view path) {
    return path.ends_with(".js") || path.ends_with(".mjs");
}

CompiledModule compile(JSContext* ctx, const contract::EmbeddedFile& file) {
    const std::string name = std::format("{}{}", contract::kBuiltInPrefix, file.path);
    const std::string source(file.source);
    const JsRef module(ctx, JS_Eval(ctx, source.c_str(), source.size(), name.c_str(),
                                    JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY));
    if (module.is_exception()) {
        throw core::Error::failed(std::format("{}: {}", name, take_exception(ctx).describe()));
    }
    std::size_t size = 0;
    constexpr int flags = JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE;
    std::uint8_t* bytes = JS_WriteObject(ctx, &size, module.get(), flags);
    if (bytes == nullptr) {
        throw core::Error::failed(std::format("{}: the engine could not write bytecode", name));
    }
    // The bytes are text-typed so they embed as one string literal.
    CompiledModule compiled{std::string(file.path), std::string(bytes, bytes + size)};
    js_free(ctx, bytes);
    return compiled;
}

} // namespace

std::vector<CompiledModule> compile_builtins(contract::ModuleLoader modules) {
    contract::EngineHost host(std::move(modules),
                              [](contract::Uncaught, const contract::JsError&) {});
    EngineState state(host, {});
    const Runtime runtime;
    state.attach(runtime.context());
    install_module_loader(runtime.get(), state);
    std::vector<CompiledModule> compiled;
    for (const auto& file : host.modules().files()) {
        if (is_module(file.path)) {
            compiled.push_back(compile(runtime.context(), file));
        }
    }
    return compiled;
}

void check_bytecode_version(std::string_view built_with) {
    if (built_with != quickjs_version()) {
        throw core::Error::failed(
            std::format("the built-in JS was precompiled with QuickJS-ng {} but this runs {}",
                        built_with, quickjs_version()));
    }
}

} // namespace lunebar::engine
