#pragma once

#include "engine_state.hpp"

namespace lunebar::engine {

/// Routes the runtime's module resolution and loading to the host's `ModuleLoader`.
void install_module_loader(JSRuntime* runtime, EngineState& state);

} // namespace lunebar::engine
