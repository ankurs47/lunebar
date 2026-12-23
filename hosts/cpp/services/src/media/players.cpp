#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/services/media/convert.hpp"
#include "lunebar/services/media/mpris.hpp"

#include <algorithm>
#include <array>

namespace lunebar::services::media {

namespace dbus = platform::dbus;

namespace {

constexpr auto kPath = "/org/mpris/MediaPlayer2";
constexpr auto kRootInterface = "org.mpris.MediaPlayer2";
constexpr auto kPlayerInterface = "org.mpris.MediaPlayer2.Player";

/// Changes after which the position read earlier no longer holds.
constexpr std::array<std::string_view, 3> kMoves{"PlaybackStatus", "Metadata", "Rate"};

// One player's proxy for `iface`, or none when it went, or didn't answer in time.
core::Task<dbus::Proxy> open_proxy(core::Scheduler* scheduler, dbus::Connection connection,
                                   std::string name, std::string iface, std::stop_token stop) {
    try {
        co_return co_await dbus::make_proxy(
            *scheduler, std::move(connection),
            {.name = name, .path = kPath, .iface = std::move(iface)}, Gio::DBus::ProxyFlags::NONE,
            dbus::kTimeout, std::move(stop));
    } catch (const core::Error& error) {
        core::log_debug("media", "{}: {}", name, error.what());
        co_return nullptr;
    }
}

} // namespace

Player Mpris::Entry::to_player() const {
    auto result = player_of(player.proxy()->get_name().raw(), dbus::cached_json(*root.proxy()),
                            dbus::cached_json(*player.proxy()));
    result.position = position;
    return result;
}

double Mpris::Entry::rate_now() const {
    const auto now = to_player();
    return now.status == "playing" ? now.rate : 0.0;
}

// Stores a reading of the position, counted on from now at the player's current rate.
void Mpris::Entry::set_position(std::optional<Position> read) {
    position = read;
    counted_rate = rate_now();
}

// Moves the reading forward to now at the rate it was counting on at, before a change of status,
// track or rate: until the player is asked again, the position then holds where it was, instead of
// jumping back to where the reading was taken.
void Mpris::Entry::reanchor(core::Clock::time_point now) {
    if (position) {
        const auto elapsed = std::max(now - position->at, core::Clock::duration::zero());
        position->seconds += std::chrono::duration<double>(elapsed).count() * counted_rate;
        position->at = now;
    }
    counted_rate = rate_now();
}

Mpris::Entry* Mpris::entry(const std::string& name) {
    if (!session_) {
        return nullptr;
    }
    const auto found = session_->players.find(name);
    return found == session_->players.end() ? nullptr : &found->second;
}

void Mpris::add_player(const std::string& name) {
    // Already here, or on its way: `ListNames` and `NameOwnerChanged` may both say so.
    if (!session_ || !session_->connection || session_->players.contains(name) ||
        session_->arriving.contains(name)) {
        return;
    }
    auto scope = std::make_unique<core::TaskScope>();
    scope->spawn(open, weak_from_this(), &scheduler_, session_->connection, name);
    session_->arriving.emplace(name, std::move(scope));
}

// The proxies for `name` are made, or it went before they were.
core::Task<void> Mpris::open(std::stop_token stop, std::weak_ptr<Mpris> weak,
                             core::Scheduler* scheduler, dbus::Connection connection,
                             std::string name) {
    auto root = co_await open_proxy(scheduler, connection, name, kRootInterface, stop);
    dbus::Proxy player;
    if (root) {
        player = co_await open_proxy(scheduler, connection, name, kPlayerInterface, stop);
    }
    // A proxy for a name with no owner is made all the same. The departure of a name that left
    // while `ListNames` was out is handled before the listing says it is there: this is the only
    // place that notices.
    if (player && player->get_name_owner().empty()) {
        player.reset();
    }
    const auto self = weak.lock();
    if (!self || stop.stop_requested()) {
        co_return;
    }
    if (!player) {
        self->arrived(name, std::nullopt);
        co_return;
    }
    auto on_change = [weak] {
        if (const auto mpris = weak.lock()) {
            mpris->refresh();
        }
    };
    auto moved = dbus::WatchedProxy(std::move(player))
                     .on_properties_changed(dbus::WatchedProxy::Changed(
                         [weak, name](const Gio::DBus::Proxy::MapChangedProperties& changed) {
                             if (const auto mpris = weak.lock()) {
                                 mpris->properties_moved(name, changed);
                             }
                         }))
                     .on_signal([weak, name](std::string_view signal,
                                             const Glib::VariantContainerBase& /*parameters*/) {
                         if (const auto mpris = weak.lock(); mpris && signal == "Seeked") {
                             mpris->sync_position(name);
                         }
                     });
    self->arrived(name, Entry(dbus::WatchedProxy(std::move(root))
                                  .on_properties_changed(std::function<void()>(on_change)),
                              std::move(moved)));
}

void Mpris::arrived(const std::string& name, std::optional<Entry> made) {
    if (!session_) {
        return;
    }
    // Done: the task is the caller, so the scope goes once it is over.
    if (const auto arriving = session_->arriving.find(name); arriving != session_->arriving.end()) {
        scheduler_.post([scope = std::move(arriving->second)] {});
        session_->arriving.erase(arriving);
    }
    if (made) {
        session_->players.insert_or_assign(name, std::move(*made));
    }
    sync_position(name);
    settle();
    refresh();
}

// A change of the player interface: a refresh, and a new position when one of `kMoves` changed.
void Mpris::properties_moved(const std::string& name,
                             const Gio::DBus::Proxy::MapChangedProperties& changed) {
    const bool moved = std::ranges::any_of(
        kMoves, [&](std::string_view key) { return changed.contains(std::string(key)); });
    if (moved) {
        if (auto* const found = entry(name)) {
            found->reanchor(scheduler_.now());
        }
        sync_position(name);
    }
    refresh();
}

// Reads the player's position now, while positions are followed.
void Mpris::sync_position(const std::string& name) {
    auto* const found = entry(name);
    if (found == nullptr || !follow_.position) {
        return;
    }
    // The read in flight is abandoned, here or with the entry; its scope goes after, not inside.
    if (found->reading) {
        found->reading->request_stop();
        scheduler_.post([old = std::move(found->reading)] {});
    }
    found->reading = std::make_unique<core::TaskScope>();
    found->reading->spawn(read_position, weak_from_this(), &scheduler_, name,
                          found->player.proxy());
}

core::Task<void> Mpris::read_position(std::stop_token stop, std::weak_ptr<Mpris> weak,
                                      core::Scheduler* scheduler, std::string name,
                                      dbus::Proxy player) {
    std::optional<Position> position;
    try {
        const auto value =
            co_await dbus::get_property(*scheduler, std::move(player), "Position", stop);
        const auto seconds = position_seconds(dbus::to_json(const_cast<GVariant*>(value.gobj())));
        if (seconds) {
            position = Position{.seconds = *seconds, .at = scheduler->now()};
        }
    } catch (const core::Error&) {
        if (stop.stop_requested()) {
            co_return;
        }
    }
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        self->position_read(name, position);
    }
}

void Mpris::position_read(const std::string& name, std::optional<Position> position) {
    // Positions may have stopped being followed while the read was out.
    if (!follow_.position) {
        return;
    }
    if (auto* const found = entry(name)) {
        found->set_position(position);
    }
    refresh();
}

void Mpris::follow_position(bool on) {
    std::vector<std::string> names;
    for (const auto& [name, entry] : session_->players) {
        names.push_back(name);
    }
    if (!on) {
        for (auto& [name, entry] : session_->players) {
            entry.position.reset();
            if (entry.reading) {
                entry.reading->request_stop();
                scheduler_.post([old = std::move(entry.reading)] {});
            }
        }
        refresh();
        return;
    }
    for (const auto& name : names) {
        sync_position(name);
    }
}

} // namespace lunebar::services::media
