#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/services/media/snapshot.hpp"

#include <optional>
#include <vector>

namespace lunebar::services::media {

/// The media snapshot as `svc.media`'s field values, in the table's order; `now` is when the
/// position is counted to.
[[nodiscard]] std::vector<contract::Value> values_of(const Snapshot& snapshot,
                                                     core::Clock::time_point now);

/// The current player's position in seconds, to a tenth: where it was read, plus the time since
/// at the player's rate while it plays, never past its end. None while it isn't read.
[[nodiscard]] std::optional<double> position_of(const Snapshot& snapshot,
                                                core::Clock::time_point now);

/// The current player, if there is one.
[[nodiscard]] const Player* current_player(const Snapshot& snapshot);

} // namespace lunebar::services::media
