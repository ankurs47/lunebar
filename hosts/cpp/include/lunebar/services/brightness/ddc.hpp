#pragma once

#include "lunebar/core/process.hpp"
#include "lunebar/core/task.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunebar::services::brightness {

/// A monitor `ddcutil detect` found.
struct Monitor {
    std::uint32_t bus = 0;
    std::string model;
    std::optional<std::string> output;

    [[nodiscard]] bool operator==(const Monitor&) const = default;
};

/// The valid displays of `detect --terse`, each a block opening `Display <n>`; `Invalid display`
/// and `Phantom display` blocks are left out.
[[nodiscard]] std::vector<Monitor> parse_detect(std::string_view text);

/// `VCP 10 C 50 100` -> (50, 100): the brightness and its range.
[[nodiscard]] std::optional<std::pair<std::uint32_t, std::uint32_t>>
parse_vcp(std::string_view text);

/// `ddcutil` arguments for `command` on a monitor `detect` found. `detect` already ran ddcutil's
/// DDC checks; repeating them on every call takes about ten more I2C transfers, five times the
/// time and CPU of a read alone.
[[nodiscard]] std::vector<std::string> on_bus(std::uint32_t bus, std::vector<std::string> command);

/// DDC/CI through ddcutil: `detect --terse` lists the monitors, `getvcp 10 --brief` reads the
/// brightness (VCP feature 0x10), `setvcp 10 <n> --noverify` writes it. Each run is a subprocess
/// with a timeout, so nothing waits on the I2C bus (about 0.05 s a call). Failures throw
/// `core::Error` with a reason a person can read.
class Ddc {
public:
    explicit Ddc(core::ProcessExecutor& executor) : executor_(executor) {}

    /// The monitors that answer DDC/CI; an error without ddcutil.
    [[nodiscard]] core::Task<std::vector<Monitor>> detect(std::stop_token stop) const;
    /// The brightness of the monitor on `bus`: (current, max).
    [[nodiscard]] core::Task<std::pair<std::uint32_t, std::uint32_t>>
    read(std::uint32_t bus, std::stop_token stop) const;
    [[nodiscard]] core::Task<void> write(std::uint32_t bus, std::uint32_t raw,
                                         std::stop_token stop) const;

private:
    [[nodiscard]] core::Task<std::string>
    run(std::vector<std::string> args, std::chrono::milliseconds limit, std::stop_token stop) const;

    core::ProcessExecutor& executor_;
};

} // namespace lunebar::services::brightness
