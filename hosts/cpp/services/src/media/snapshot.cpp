#include "lunebar/services/media/snapshot.hpp"

#include <algorithm>
#include <format>

namespace lunebar::services::media {

namespace {

std::string_view command_name(Command command) {
    switch (command) {
    case Command::Play:
        return "Play";
    case Command::Pause:
        return "Pause";
    case Command::PlayPause:
        return "PlayPause";
    case Command::Stop:
        return "Stop";
    case Command::Next:
        return "Next";
    case Command::Previous:
        return "Previous";
    case Command::Raise:
        return "Raise";
    }
    return {};
}

void apply_command(Player& player, Command command) {
    switch (command) {
    case Command::Play:
        player.status = "playing";
        break;
    case Command::Pause:
        player.status = "paused";
        break;
    case Command::PlayPause:
        player.status = player.status == "playing" ? "paused" : "playing";
        break;
    case Command::Stop:
        player.status = "stopped";
        break;
    case Command::Next:
    case Command::Previous:
    case Command::Raise:
        break;
    }
}

void apply(Snapshot& snapshot, const Request& request, core::Clock::time_point now) {
    const auto found = std::ranges::find(snapshot.players, request.player, &Player::id);
    if (found == snapshot.players.end()) {
        return;
    }
    switch (request.type) {
    case Request::Type::Command:
        apply_command(*found, request.command);
        break;
    case Request::Type::Volume:
        found->volume = request.number;
        break;
    case Request::Type::Shuffle:
        found->shuffle = request.on;
        break;
    case Request::Type::Repeat:
        found->repeat = request.repeat;
        break;
    case Request::Type::Position:
        found->position = Position{.seconds = request.number, .at = now};
        break;
    }
}

// A number the way Rust's Debug shows a float: `70.0`.
std::string float_text(double number) {
    auto text = std::format("{}", number);
    if (text.find_first_of(".en") == std::string::npos) {
        text += ".0";
    }
    return text;
}

} // namespace

std::string describe(const Request& request) {
    switch (request.type) {
    case Request::Type::Command:
        return std::format("Command(\"{}\", {})", request.player, command_name(request.command));
    case Request::Type::Volume:
        return std::format("Volume(\"{}\", {})", request.player, float_text(request.number));
    case Request::Type::Shuffle:
        return std::format("Shuffle(\"{}\", {})", request.player, request.on);
    case Request::Type::Repeat:
        return std::format("Repeat(\"{}\", \"{}\")", request.player, request.repeat);
    case Request::Type::Position:
        return std::format("Position(\"{}\", {})", request.player, float_text(request.number));
    }
    return {};
}

Write FakeBackend::send(Request request) {
    record(request);
    const auto now = scheduler_.now();
    update([&](Snapshot& snapshot) { apply(snapshot, request, now); });
    return nothing_sent();
}

} // namespace lunebar::services::media
