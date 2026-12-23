#include "lunebar/services/media/current.hpp"

#include <algorithm>

namespace lunebar::services::media {

std::optional<std::string> Current::pick(const std::vector<Player>& players) {
    std::set<std::string> playing;
    for (const auto& player : players) {
        if (player.status == "playing") {
            playing.insert(player.id);
        }
    }
    // Of several that started at once, the first, as when none stays.
    const auto started = std::ranges::find_if(players, [&](const Player& player) {
        return playing.contains(player.id) && !playing_.contains(player.id);
    });
    if (started != players.end()) {
        chosen_ = started->id;
    } else if (!keeps(players, playing)) {
        const auto first = std::ranges::find_if(
            players, [&](const Player& player) { return playing.contains(player.id); });
        if (first != players.end()) {
            chosen_ = first->id;
        } else {
            chosen_ = players.empty() ? std::nullopt : std::optional(players.front().id);
        }
    }
    playing_ = std::move(playing);
    return chosen_;
}

// The chosen player stays while it's there, and plays or nothing else does.
bool Current::keeps(const std::vector<Player>& players,
                    const std::set<std::string>& playing) const {
    if (!chosen_) {
        return false;
    }
    const bool there =
        std::ranges::any_of(players, [&](const Player& player) { return player.id == *chosen_; });
    return there && (playing.contains(*chosen_) || playing.empty());
}

} // namespace lunebar::services::media
