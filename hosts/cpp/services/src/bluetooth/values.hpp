#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/services/bluetooth/snapshot.hpp"

#include <vector>

namespace lunebar::services::bluetooth {

/// The bluetooth snapshot as `svc.bluetooth`'s field values, in the table's order.
[[nodiscard]] std::vector<contract::Value> values_of(const Snapshot& snapshot);

} // namespace lunebar::services::bluetooth
