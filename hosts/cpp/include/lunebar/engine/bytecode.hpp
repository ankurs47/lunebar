#pragma once

#include "lunebar/contract/module_loader.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace lunebar::engine {

/// One built-in module as QuickJS-ng bytecode, without its source text.
struct CompiledModule {
    std::string path;
    std::string bytecode;
};

/// Compiles every `.js` and `.mjs` file of `modules` (imports resolved through it, so a missing or
/// broken import fails here, not at run time). Throws `core::Error` naming the module that fails.
[[nodiscard]] std::vector<CompiledModule> compile_builtins(contract::ModuleLoader modules);

/// Bytecode is tied to the exact library that wrote it: throws `core::Error` unless `built_with`
/// is the version this engine runs.
void check_bytecode_version(std::string_view built_with);

} // namespace lunebar::engine
