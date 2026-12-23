#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"

#include <chrono>
#include <cstdint>

namespace lunebar::bridge {

/// The longest delay a timer keeps: GLib takes a `u32` of milliseconds, so a longer one would wrap
/// to a short one.
inline constexpr std::chrono::milliseconds kLongestTimer{UINT32_MAX};

/// How long `timeout(ms, coarse)` waits: `ms` limited to what a timer keeps, and rounded up to
/// whole seconds when `coarse`. (The scheduler has no seconds timer yet, so wakeups do not share.)
[[nodiscard]] std::chrono::milliseconds timer_delay(std::int64_t ms, bool coarse) noexcept;

/// The `time` host functions: timers, idle callbacks and formatting.
class TimeHandlers final : public contract::bindings::time::Handlers {
public:
    explicit TimeHandlers(Bridge& bridge) noexcept : bridge_(bridge) {}

    contract::Value format_time(std::string format, std::int64_t unix_us,
                                std::optional<std::string> timezone) override;
    std::unique_ptr<contract::Resource> timeout(std::int64_t ms, bool coarse,
                                                contract::bindings::EventEmitter events) override;
    std::unique_ptr<contract::Resource> idle(std::string priority,
                                             contract::bindings::EventEmitter events) override;
    /// Never fires until the system bus is built (Stage B step 5, logind's `PrepareForSleep`).
    std::unique_ptr<contract::Resource> resumes(contract::bindings::EventEmitter events) override;

private:
    Bridge& bridge_;
};

} // namespace lunebar::bridge
