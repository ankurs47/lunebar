#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/services/network/snapshot.hpp"

#include <vector>

namespace lunebar::services::network {

/// The network snapshot as `svc.network`'s field values, in the table's order.
[[nodiscard]] std::vector<contract::Value> values_of(const Snapshot& snapshot);

} // namespace lunebar::services::network
