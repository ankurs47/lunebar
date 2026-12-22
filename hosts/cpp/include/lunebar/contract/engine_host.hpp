#pragma once

#include "lunebar/contract/engine.hpp"
#include "lunebar/contract/module_loader.hpp"

#include <chrono>
#include <deque>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace lunebar::contract {

/// How long one entry into JS may run before it is interrupted (`docs/design/diagnostics.md`).
inline constexpr std::chrono::milliseconds kEntryLimit{5000};

/// A host function, given its positional arguments raw: the generated registrars parse them into
/// typed ones (`Args`), so a malformed call throws before the handler runs.
using HostFn = std::move_only_function<Value(std::span<const Value>)>;

/// What went wrong in JS that no caller could catch.
enum class Uncaught : std::uint8_t {
    Callback, ///< A callback the host dispatched threw.
    Job,      ///< A promise job threw.
    Rejection ///< A promise nobody handled rejected.
};

[[nodiscard]] std::string_view describe(Uncaught what) noexcept;

struct NamedHostFn {
    std::string name;
    HostFn fn;
};

/// What an engine is given: the host functions, the module loader, where uncaught errors go, and
/// the re-entry queue every engine shares. An engine takes the functions and so owns what they
/// capture: they are destroyed with it, not with the host.
class EngineHost {
public:
    using Report = std::move_only_function<void(Uncaught, JsError)>;

    EngineHost(ModuleLoader modules, Report report)
        : modules_(std::move(modules)), report_(std::move(report)) {}

    /// Adds a host function, installed as `__host.<name>` when the engine starts.
    void add(std::string name, HostFn fn);
    /// Adds a host function that reads its arguments through `Args` (named for its errors).
    template <typename F> void add_with_args(std::string name, F fn) {
        add(name, [name, fn = std::move(fn)](std::span<const Value> raw) mutable -> Value {
            return fn(Args(name, raw));
        });
    }
    /// Hands the host functions to the engine; empty after the first call.
    [[nodiscard]] std::vector<NamedHostFn> take_functions() noexcept {
        return std::move(functions_);
    }

    [[nodiscard]] ModuleLoader& modules() noexcept { return modules_; }

    /// Whether JS is running now: a delivery must then be queued, not dispatched.
    [[nodiscard]] bool is_running() const noexcept { return running_; }
    void set_running(bool running) noexcept { running_ = running; }

    /// Queues a delivery that arrived while JS was running; it runs before the host call returns.
    void queue(Delivery delivery) { queue_.push_back(std::move(delivery)); }
    [[nodiscard]] std::optional<Delivery> next_queued();
    void clear_queue() noexcept { queue_.clear(); }

    void report(Uncaught what, JsError error) { report_(what, std::move(error)); }

private:
    ModuleLoader modules_;
    Report report_;
    std::vector<NamedHostFn> functions_;
    std::deque<Delivery> queue_;
    bool running_ = false;
};

} // namespace lunebar::contract
