#pragma once

#include "lunebar/contract/js_error.hpp"
#include "lunebar/contract/value.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace lunebar::contract {

using HandleId = std::uint32_t;
using Token = std::uint32_t;
using CallbackId = std::uint32_t;

/// A call into JS's `dispatch(id, kind, payload)`: a callback the JS layer registered, by id.
struct Delivery {
    CallbackId callback = 0;
    std::string kind;
    Value payload;
};

/// The engine's memory by kind (`lunebar msg heap`).
struct MemoryStats {
    std::int64_t bytes = 0;
    std::int64_t objects = 0;
    std::int64_t strings = 0;
    std::int64_t functions = 0;
    std::int64_t shapes = 0;
    std::int64_t atoms = 0;
};

/// One JS runtime (`docs/design/host.md`, "Entries and the dispatch model"). Every entry (`import`,
/// `dispatch`) runs promise jobs and queued deliveries until none are left, and is interrupted
/// after the entry limit. What JS throws that no caller catches goes to `EngineHost::report`.
class Engine {
public:
    virtual ~Engine() = default;

    /// Imports a module. Its top-level awaits may still be pending when this returns; a module
    /// that fails to load or throws is an error.
    [[nodiscard]] virtual std::expected<void, JsError> import(std::string_view specifier) = 0;
    /// Calls the dispatch function the JS layer saved; what it throws is reported, not returned.
    virtual void dispatch(Delivery delivery) = 0;
    [[nodiscard]] virtual MemoryStats memory() const = 0;
    /// Frees the dispatch function and drops queued deliveries; the engine is destroyed after.
    virtual void shutdown() = 0;
};

} // namespace lunebar::contract
