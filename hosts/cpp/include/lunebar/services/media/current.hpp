#pragma once

#include "lunebar/services/media/snapshot.hpp"

#include <optional>
#include <set>
#include <string>

namespace lunebar::services::media {

/// Which player the bar shows: the one that started playing last; while it plays or nothing else
/// does, it stays, even paused; when it goes, a playing one, else the first.
class Current {
public:
    /// The id of the current player among `players` (in their order) after this change.
    [[nodiscard]] std::optional<std::string> pick(const std::vector<Player>& players);

private:
    [[nodiscard]] bool keeps(const std::vector<Player>& players,
                             const std::set<std::string>& playing) const;

    std::optional<std::string> chosen_;
    std::set<std::string> playing_;
};

} // namespace lunebar::services::media
