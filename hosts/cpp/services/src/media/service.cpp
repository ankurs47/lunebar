#include "lunebar/services/media/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/arguments.hpp"
#include "lunebar/services/media/mpris.hpp"

#include "values.hpp"
#include "writes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace lunebar::services::media {

using contract::HostError;
using contract::Value;
using namespace std::chrono_literals;

namespace {

Follow follow_of(const Feeds& feeds) {
    return {.players = feeds.running("players"), .position = feeds.running("position")};
}

struct Named {
    Command command;
    // The method is for one player, named by its first argument.
    bool for_item;
};

// `play` is `Play`; `play_pause_player` is `PlayPause`, for the item method of that name.
std::optional<Named> command_of(std::string_view method) {
    static constexpr std::array<std::pair<std::string_view, Command>, 7> commands{{
        {"play", Command::Play},
        {"pause", Command::Pause},
        {"play_pause", Command::PlayPause},
        {"stop", Command::Stop},
        {"next", Command::Next},
        {"previous", Command::Previous},
        {"raise", Command::Raise},
    }};
    const bool item = method.ends_with("_player");
    const auto name =
        item ? method.substr(0, method.size() - std::string_view("_player").size()) : method;
    const auto* const found =
        std::ranges::find(commands, name, &decltype(commands)::value_type::first);
    if (found == commands.end()) {
        return std::nullopt;
    }
    return Named{.command = found->second, .for_item = item};
}

std::string current_id(const Snapshot& snapshot) {
    if (!snapshot.current) {
        throw HostError::invalid("media: no player");
    }
    return *snapshot.current;
}

} // namespace

std::shared_ptr<MediaService> MediaService::make(core::Scheduler& scheduler,
                                                 std::shared_ptr<Backend> backend) {
    const std::shared_ptr<MediaService> service(new MediaService(scheduler));
    service->backend_ = backend;
    service->backed_ = Backed<Snapshot, Follow>::make(
        scheduler, contract::services::tables::kMedia, std::move(backend), follow_of,
        [&scheduler](const Snapshot& snapshot) { return values_of(snapshot, scheduler.now()); });
    // Each coalesced write becomes one request to the current backend.
    service->setter_ = Setter::make(
        "media",
        [weak = std::weak_ptr(service)](const std::string& text, const Value& value) -> Write {
            const auto self = weak.lock();
            const auto key = Key::parse(text);
            const auto request =
                self && key ? request_of(*key, value, self->backend_->snapshot()) : std::nullopt;
            return request ? self->backend_->send(*request) : nothing_sent();
        });
    service->always_on_ = service->backed_->feeds()->acquire("players");
    service->backed_->after_update([weak = std::weak_ptr(service)] {
        if (const auto self = weak.lock()) {
            self->schedule_tick();
        }
    });
    return service;
}

void MediaService::use_backend(std::shared_ptr<Backend> backend) {
    backend_ = backend;
    backed_->use_backend(std::move(backend));
}

// While the position is read and the current player plays, the next republish is due at the next
// whole second of the track; otherwise nothing is.
std::optional<std::chrono::milliseconds> MediaService::next_tick() const {
    if (!backed_->feeds()->running("position")) {
        return std::nullopt;
    }
    const auto snapshot = backend_->snapshot();
    const auto* const player = current_player(snapshot);
    const auto seconds = position_of(snapshot, scheduler_.now());
    if (player == nullptr || !seconds || player->status != "playing") {
        return std::nullopt;
    }
    // At the end of the track there's nothing to count on to, whatever the player says.
    if (player->length && *seconds >= *player->length) {
        return std::nullopt;
    }
    // A margin past the second, so the tick reads it rather than the one before.
    const double fraction = *seconds - std::floor(*seconds);
    const double wait = std::clamp(((1.0 - fraction) / player->rate) + 0.02, 0.05, 1.0);
    return std::chrono::milliseconds(std::llround(wait * 1000.0));
}

void MediaService::schedule_tick() {
    const auto delay = next_tick();
    if (!delay) {
        ticker_.reset();
        return;
    }
    ticker_ =
        core::ScopedTimer(scheduler_, scheduler_.after(*delay, [weak = std::weak_ptr(backed_)] {
            if (const auto backed = weak.lock()) {
                backed->republish();
            }
        }));
}

void MediaService::send(Request request, std::string_view feed) {
    backed_->feeds()->touch(feed);
    setter_->send_logged("media", backend_->send(std::move(request)));
}

Value MediaService::call(std::string_view method, std::span<const Value> args) {
    const auto named = command_of(method);
    if (!named) {
        throw HostError::invalid(std::format("media: no method '{}'", method));
    }
    const auto id =
        named->for_item ? id_argument("media", method, args, 0) : current_id(backend_->snapshot());
    send(Request::command_for(id, named->command), "players");
    return {};
}

void MediaService::write(std::optional<std::string_view> list, const Value& id,
                         std::string_view field, const Value& value) {
    const auto snapshot = backend_->snapshot();
    const auto key = key_of(list, id, field, snapshot.current);
    const auto checked_value = checked(key, value);
    if (!checked_value) {
        throw HostError::invalid(std::format("media: {}: {}", field, expected(key)));
    }
    backed_->feeds()->touch(key.field == Key::Field::Position ? "position" : "players");
    setter_->write(key.text(), *checked_value, current_value(snapshot, key, scheduler_.now()));
}

ServiceSpec spec(core::Scheduler& scheduler) {
    return {.name = "media",
            .options = {},
            .check = [](std::string_view, const Value&) -> std::expected<void, std::string> {
                return std::unexpected("not an option");
            },
            .lingers = true,
            .make = [&scheduler]() -> std::shared_ptr<Service> {
                return MediaService::make(scheduler,
                                          Mpris::make(scheduler, platform::dbus::Bus::session()));
            }};
}

} // namespace lunebar::services::media
