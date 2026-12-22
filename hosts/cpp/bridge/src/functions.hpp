#pragma once

#include "lunebar/bridge/bridge.hpp"

#include <chrono>
#include <cstdint>

namespace lunebar::bridge {

/// `io.token`: an owner's cancel token.
void register_tokens(Registrar& registrar, Bridge& bridge);
/// `time.timeout`: a one-shot timer.
void register_timers(Registrar& registrar, Bridge& bridge);

/// The longest delay a timer keeps: GLib takes a `u32` of milliseconds, so a longer one would wrap
/// to a short one.
inline constexpr std::chrono::milliseconds kLongestTimer{UINT32_MAX};

/// How long `timeout(ms, coarse)` waits: `ms` limited to what a timer keeps, and rounded up to
/// whole seconds when `coarse`. (The scheduler has no seconds timer yet, so wakeups do not share.)
[[nodiscard]] std::chrono::milliseconds timer_delay(std::int64_t ms, bool coarse) noexcept;

} // namespace lunebar::bridge
