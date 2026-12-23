// What the backend asks of a player: its methods and writable properties. Each request waits for
// the players to be known first, with the gate's timeout and the D-Bus one. Errors are the
// player's reasons.
#include "lunebar/core/error.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/services/media/convert.hpp"
#include "lunebar/services/media/mpris.hpp"

#include <algorithm>
#include <format>

namespace lunebar::services::media {

namespace dbus = platform::dbus;

namespace {

std::string_view method_of(Command command) {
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

core::Task<void> call(core::Scheduler* scheduler, dbus::Proxy proxy, std::string method,
                      Glib::VariantContainerBase params = {}) {
    (void)co_await dbus::call_on(*scheduler, std::move(proxy), std::move(method), std::move(params),
                                 {});
}

core::Task<void> set(core::Scheduler* scheduler, dbus::Proxy proxy, std::string property,
                     Glib::VariantBase value) {
    co_await dbus::set_property(*scheduler, std::move(proxy), std::move(property), std::move(value),
                                {});
}

// `SetPosition` names the track it's for, so a seek that comes late can't land in the next one.
core::Task<void> seek_to(core::Scheduler* scheduler, dbus::Proxy player, double seconds) {
    const auto metadata = dbus::cached_json(*player).value("Metadata", dbus::Json::object());
    const auto track = metadata.value("mpris:trackid", std::string());
    if (track.empty() || g_variant_is_object_path(track.c_str()) == 0) {
        throw core::Error::failed("no track to seek in");
    }
    const auto micros = static_cast<std::int64_t>(std::llround(seconds * 1e6));
    co_await call(scheduler, std::move(player), "SetPosition",
                  Glib::VariantContainerBase::create_tuple(
                      {Glib::Variant<Glib::DBusObjectPathString>::create(track),
                       Glib::Variant<std::int64_t>::create(micros)}));
}

} // namespace

core::Task<void> Mpris::ask(core::Scheduler* scheduler, dbus::Proxy root, dbus::Proxy player,
                            Request request) {
    switch (request.type) {
    case Request::Type::Command:
        if (request.command == Command::Raise) {
            co_await call(scheduler, std::move(root), "Raise");
        } else {
            co_await call(scheduler, std::move(player), std::string(method_of(request.command)));
        }
        break;
    case Request::Type::Volume:
        co_await set(scheduler, std::move(player), "Volume",
                     Glib::Variant<double>::create(std::max(request.number / 100.0, 0.0)));
        break;
    case Request::Type::Shuffle:
        co_await set(scheduler, std::move(player), "Shuffle",
                     Glib::Variant<bool>::create(request.on));
        break;
    case Request::Type::Repeat:
        co_await set(
            scheduler, std::move(player), "LoopStatus",
            Glib::Variant<Glib::ustring>::create(std::string(loop_status(request.repeat))));
        break;
    case Request::Type::Position:
        co_await seek_to(scheduler, std::move(player), request.number);
        break;
    }
}

// Waits for the session to be ready (its players known), then asks the player.
core::Task<void> Mpris::run(std::weak_ptr<Mpris> weak, core::Scheduler* scheduler,
                            std::shared_ptr<core::ReadyGate> ready, Request request) {
    try {
        co_await ready->wait(*scheduler, kReadyWithin, {});
    } catch (const core::Error& error) {
        throw error.kind() == core::ErrorKind::TimedOut
            ? core::Error::failed("the media players aren't available")
            : error;
    }
    dbus::Proxy root;
    dbus::Proxy player;
    if (const auto self = weak.lock()) {
        if (const auto* const found = self->entry(request.player)) {
            root = found->root.proxy();
            player = found->player.proxy();
        }
    } else {
        throw core::Error::failed("the media backend is gone");
    }
    if (!player) {
        throw core::Error::failed(std::format("{} isn't running", request.player));
    }
    const auto id = request.player;
    const bool seeks = request.type == Request::Type::Position;
    co_await ask(scheduler, std::move(root), std::move(player), std::move(request));
    // Not every player says `Seeked` after `SetPosition`.
    if (const auto self = weak.lock(); self && seeks) {
        self->sync_position(id);
    }
}

Write Mpris::send(Request request) {
    if (!session_) {
        return []() -> Write {
            throw core::Error::failed("the media players aren't followed");
            co_return;
        }();
    }
    return run(weak_from_this(), &scheduler_, session_->ready, std::move(request));
}

} // namespace lunebar::services::media
