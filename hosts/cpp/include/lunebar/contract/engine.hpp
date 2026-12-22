#pragma once

#include "lunebar/contract/value.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>

namespace lunebar::contract {

using HandleId = std::uint32_t;
using Token = std::uint32_t;
using CallbackId = std::uint32_t;

using HostFn = std::move_only_function<Value(std::span<const Value>)>;

struct MemoryStats {
    std::size_t malloc_size = 0;
    std::size_t malloc_count = 0;
    std::size_t obj_count = 0;
};

/// Virtual JS engine boundary (`docs/design/host.md`).
class Engine {
public:
    virtual ~Engine() = default;

    virtual void register_function(std::string_view name, HostFn fn) = 0;
    virtual void dispatch(CallbackId callback, std::string_view kind, Value payload) = 0;
    virtual void eval_module(std::string_view specifier, std::string_view source) = 0;
    virtual void gc() = 0;
    [[nodiscard]] virtual MemoryStats memory_stats() const = 0;
};

} // namespace lunebar::contract
