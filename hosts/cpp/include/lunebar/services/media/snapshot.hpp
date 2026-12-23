#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::media {

/// What a player lets a client do, from MPRIS's `Can*` properties.
struct Can {
    bool play = false;
    bool pause = false;
    bool next = false;
    bool previous = false;
    bool seek = false;
    bool raise = false;

    [[nodiscard]] bool operator==(const Can&) const = default;
};

/// A reading of the player's position, and when it was read: the service adds the time since, at
/// the player's rate, while it plays.
struct Position {
    double seconds = 0.0;
    core::Clock::time_point at;

    [[nodiscard]] bool operator==(const Position&) const = default;
};

/// One MPRIS player; `id` is its bus name.
struct Player {
    std::string id;
    /// Its `Identity`, else the bus name without `org.mpris.MediaPlayer2.`.
    std::string name;
    /// Its desktop entry's id (`spotify`), for `bar.icon.app`.
    std::optional<std::string> app_id;
    /// `playing`, `paused` or `stopped`.
    std::string_view status = "stopped";
    std::optional<std::string> title;
    /// The artists, joined.
    std::optional<std::string> artist;
    std::optional<std::string> album;
    /// A `file://` or `https://` URL.
    std::optional<std::string> art_url;
    /// Seconds; none for a stream with no end.
    std::optional<double> length;
    /// Percent; none when the player doesn't say.
    std::optional<double> volume;
    std::optional<bool> shuffle;
    /// `none`, `track` or `playlist`; none when the player can't repeat.
    std::optional<std::string_view> repeat;
    double rate = 1.0;
    Can can;
    /// Read while the position feed runs.
    std::optional<Position> position;

    [[nodiscard]] bool operator==(const Player&) const = default;
};

/// What the session bus last told the backend. Kept while stopped.
struct Snapshot {
    /// The session bus answers.
    bool available = false;
    /// By name, then id.
    std::vector<Player> players;
    /// The id of the player the bar shows.
    std::optional<std::string> current;

    [[nodiscard]] bool operator==(const Snapshot&) const = default;
};

enum class Command : unsigned char { Play, Pause, PlayPause, Stop, Next, Previous, Raise };

/// A request for the player with the id.
struct Request {
    enum class Type : unsigned char { Command, Volume, Shuffle, Repeat, Position };

    Type type = Type::Command;
    std::string player;
    media::Command command = media::Command::Play;
    /// Percent for a volume, seconds for a position.
    double number = 0.0;
    bool on = false;
    std::string_view repeat = "none";

    [[nodiscard]] static Request command_for(std::string player, media::Command command) {
        auto request = of(Type::Command, std::move(player));
        request.command = command;
        return request;
    }
    [[nodiscard]] static Request volume(std::string player, double percent) {
        auto request = of(Type::Volume, std::move(player));
        request.number = percent;
        return request;
    }
    [[nodiscard]] static Request shuffle(std::string player, bool on) {
        auto request = of(Type::Shuffle, std::move(player));
        request.on = on;
        return request;
    }
    [[nodiscard]] static Request repeat_mode(std::string player, std::string_view mode) {
        auto request = of(Type::Repeat, std::move(player));
        request.repeat = mode;
        return request;
    }
    /// Seconds into the current track.
    [[nodiscard]] static Request position(std::string player, double seconds) {
        auto request = of(Type::Position, std::move(player));
        request.number = seconds;
        return request;
    }

    [[nodiscard]] bool operator==(const Request&) const = default;

private:
    [[nodiscard]] static Request of(Type type, std::string player) {
        Request request;
        request.type = type;
        request.player = std::move(player);
        return request;
    }
};

/// A request as text, for logs and for tests: `Command("a", Pause)`.
[[nodiscard]] std::string describe(const Request& request);

/// What the backend follows while connected: the players, and their positions.
struct Follow {
    bool players = false;
    bool position = false;

    [[nodiscard]] bool operator==(const Follow&) const = default;
};

/// Connects and follows what its `Follow` says; disconnects when it says nothing.
class Backend : public Source<Snapshot, Follow> {
public:
    /// Sends `request`; the write ends once the player has answered, or fails with a reason a
    /// person can read.
    [[nodiscard]] virtual Write send(Request request) = 0;
};

/// A backend for tests and `lunebar --test`: the test sets the snapshot and reads back what was
/// followed and sent. Requests are applied to the snapshot, as a player would confirm them.
class FakeBackend final : public FakeSource<Backend, Snapshot, Follow, Request> {
public:
    /// Counts positions from `now`.
    explicit FakeBackend(core::Scheduler& scheduler) : scheduler_(scheduler) {}

    Write send(Request request) override;

private:
    core::Scheduler& scheduler_;
};

} // namespace lunebar::services::media
