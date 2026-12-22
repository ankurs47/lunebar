#pragma once

#include "lunebar/bridge/bridge.hpp"

#include <chrono>
#include <cstdint>

namespace lunebar::bridge {

/// `io.token`: an owner's cancel token.
void register_tokens(Registrar& registrar, Bridge& bridge);

} // namespace lunebar::bridge
