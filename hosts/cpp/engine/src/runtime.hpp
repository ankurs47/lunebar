#pragma once

#include <quickjs.h>

namespace lunebar::engine {

/// A JS runtime and its one context, freed in that order. Throws `core::Error` when either cannot
/// be created.
class Runtime {
public:
    Runtime();
    ~Runtime();

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    [[nodiscard]] JSRuntime* get() const noexcept { return runtime_; }
    [[nodiscard]] JSContext* context() const noexcept { return context_; }

private:
    JSRuntime* runtime_ = nullptr;
    JSContext* context_ = nullptr;
};

} // namespace lunebar::engine
