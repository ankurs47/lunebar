#pragma once

#include "lunebar/contract/value.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace lunebar::services {

/// The `at`th argument of `service`'s `method` as an id (text); `HostError::invalid` naming the
/// call when it is missing or not text.
[[nodiscard]] std::string id_argument(std::string_view service, std::string_view method,
                                      std::span<const contract::Value> args, std::size_t at);

} // namespace lunebar::services
