#pragma once

#include "lunebar/contract/host_error.hpp"
#include "lunebar/contract/value.hpp"

#include <chrono>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace lunebar::services {

/// A service operation that failed: `"<service>: <action>: <reason>"`, its reason alone to show.
[[nodiscard]] contract::HostError action_failed(std::string_view service, std::string_view action,
                                                std::string_view reason);

/// A service's own wrong-argument errors speak to the config, so they are `Usage`.
[[nodiscard]] contract::HostError for_config(const contract::HostError& error);

/// `services.<name>.linger`: seconds, such as 10.
[[nodiscard]] std::expected<std::chrono::milliseconds, std::string>
linger(const contract::Value& value);

/// `services.<name>.interval`: how often to read, in seconds, at least 1.
[[nodiscard]] std::expected<std::chrono::milliseconds, std::string>
interval(const contract::Value& value);

/// The error for an option no service takes, naming those it takes.
[[nodiscard]] std::string unknown_option(std::span<const std::string_view> names);

} // namespace lunebar::services
