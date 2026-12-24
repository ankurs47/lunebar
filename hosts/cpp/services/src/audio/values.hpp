#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/services/audio/snapshot.hpp"

#include <vector>

namespace lunebar::services::audio {

/// The audio snapshot as `svc.audio`'s field values, in the table's order.
[[nodiscard]] std::vector<contract::Value> values_of(const Snapshot& snapshot, double max_volume);

} // namespace lunebar::services::audio
