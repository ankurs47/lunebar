#pragma once

#include "engine_state.hpp"

namespace lunebar::engine {

/// Installs the global `__host`: each host function, `set_dispatch` for the JS layer's one saved
/// function, and `gc` for tests that check freeing with a `WeakRef`. The functions are owned by
/// the context: they are destroyed with it.
void install_host_object(EngineState& state, std::vector<contract::NamedHostFn> functions);

} // namespace lunebar::engine
