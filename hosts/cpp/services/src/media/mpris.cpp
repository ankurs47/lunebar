#include "lunebar/services/media/mpris.hpp"

#include "lunebar/core/log.hpp"
#include "lunebar/services/media/convert.hpp"

#include <algorithm>

namespace lunebar::services::media {

namespace dbus = platform::dbus;

namespace {

constexpr auto kNamespace = "org.mpris.MediaPlayer2";

// Players are named under the MPRIS prefix; playerctld mirrors another player, which would list
// twice.
bool is_player(std::string_view name) {
    return name.starts_with(kBusPrefix) && short_name(name) != "playerctld";
}

} // namespace

Mpris::Session::~Session() {
    ready->mark_failed(core::Error::failed("the media players aren't available"));
}

std::shared_ptr<Mpris> Mpris::make(core::Scheduler& scheduler, dbus::Bus bus) {
    return std::shared_ptr<Mpris>(new Mpris(scheduler, std::move(bus)));
}

Mpris::~Mpris() = default;

std::vector<std::string> Mpris::player_ids() const {
    std::vector<std::string> ids;
    if (session_) {
        for (const auto& [name, entry] : session_->players) {
            ids.push_back(name);
        }
    }
    return ids;
}

dbus::Proxy Mpris::player_proxy(const std::string& id) const {
    if (!session_) {
        return nullptr;
    }
    const auto found = session_->players.find(id);
    return found == session_->players.end() ? nullptr : found->second.player.proxy();
}

void Mpris::follow(const Follow& follow) {
    const auto before = std::exchange(follow_, follow);
    // Positions belong to players, so following either needs the connection.
    const bool wanted = follow.players || follow.position;
    if (wanted && !session_) {
        start();
    } else if (!wanted && session_) {
        stop();
    }
    if (session_ && before.position != follow.position) {
        follow_position(follow.position);
    }
}

void Mpris::start() {
    session_ = std::make_unique<Session>();
    session_->connecting.spawn(connect, weak_from_this(), &scheduler_, bus_);
}

void Mpris::stop() {
    // A scope must not be freed from inside its own child: this may run in one.
    session_->connecting.request_stop();
    scheduler_.post([session = std::move(session_)] {});
}

core::Task<void> Mpris::connect(std::stop_token stop, std::weak_ptr<Mpris> weak,
                                core::Scheduler* scheduler, dbus::Bus bus) {
    dbus::Connection connection;
    std::string failure;
    try {
        connection = co_await bus.connect(*scheduler, stop);
    } catch (const core::Error& error) {
        if (stop.stop_requested()) {
            co_return;
        }
        failure = error.what();
    }
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        if (connection) {
            self->connected(std::move(connection));
        } else {
            self->unreachable(failure);
        }
    }
}

void Mpris::connected(dbus::Connection connection) {
    if (!session_) {
        return;
    }
    session_->connection = connection;
    session_->names = std::make_unique<dbus::NamespaceWatch>(
        scheduler_, std::move(connection), kNamespace,
        [weak = weak_from_this()](std::string_view name, bool had_owner, bool has_owner) {
            if (const auto self = weak.lock()) {
                self->owner_changed(name, had_owner, has_owner);
            }
        },
        [weak = weak_from_this()] {
            if (const auto self = weak.lock(); self && self->session_) {
                self->session_->listed = true;
                self->settle();
            }
        });
    refresh();
}

void Mpris::unreachable(const std::string& reason) {
    core::log_warn("media", "can't reach the session bus: {}", reason);
    if (session_) {
        session_->ready->mark_failed(core::Error::failed("can't reach the session bus"));
    }
    // Publishes `available: false`, so the fields aren't pending for good.
    refresh();
}

// A name appeared, went, or changed hands.
void Mpris::owner_changed(std::string_view name, bool had_owner, bool has_owner) {
    if (!session_ || !is_player(name)) {
        return;
    }
    const std::string id(name);
    if (had_owner) {
        session_->players.erase(id);
        if (const auto arriving = session_->arriving.find(id);
            arriving != session_->arriving.end()) {
            scheduler_.post([scope = std::move(arriving->second)] {});
            session_->arriving.erase(arriving);
        }
        // The last one still arriving may have been the one the gate waited for.
        settle();
    }
    if (has_owner) {
        add_player(id);
    }
    refresh();
}

// Opens the gate once the names are listed and no player is still arriving.
void Mpris::settle() {
    if (session_ && session_->listed && session_->arriving.empty()) {
        session_->ready->mark_ready();
    }
}

// Stopped, the snapshot stays as it was.
void Mpris::refresh() {
    if (!session_) {
        return;
    }
    std::vector<Player> players;
    for (const auto& [name, entry] : session_->players) {
        players.push_back(entry.to_player());
    }
    std::ranges::sort(players, [](const Player& a, const Player& b) {
        return std::tie(a.name, a.id) < std::tie(b.name, b.id);
    });
    auto current = current_.pick(players);
    snapshot_ = {.available = session_->connection != nullptr,
                 .players = std::move(players),
                 .current = std::move(current)};
    notifier_.notify();
}

} // namespace lunebar::services::media
