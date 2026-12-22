#pragma once

#include "lunebar/contract/engine.hpp"
#include "lunebar/contract/engine_host.hpp"

#include <chrono>
#include <memory>
#include <string_view>

namespace lunebar::engine {

struct EngineOptions {
    /// How long one entry into JS may run before it is interrupted.
    std::chrono::milliseconds entry_limit = contract::kEntryLimit;
};

/// A QuickJS-ng runtime behind `contract::Engine`. It takes the host's functions, so `host` must
/// outlive it. Throws `core::Error` when the runtime cannot be created.
[[nodiscard]] std::unique_ptr<contract::Engine> make_quickjs_engine(contract::EngineHost& host,
                                                                    EngineOptions options = {});

/// The QuickJS-ng library version this was built against, as `major.minor.patch`. Precompiled
/// bytecode is tied to it exactly.
[[nodiscard]] std::string_view quickjs_version() noexcept;

} // namespace lunebar::engine
