#pragma once

#include "lunebar/core/primitives.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/dbus/watched_proxy.hpp"
#include "lunebar/services/media/current.hpp"
#include "lunebar/services/media/snapshot.hpp"

#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace lunebar::services::media {

/// The MPRIS backend: while followed, a connection to the session bus, a watch on names under
/// `org.mpris.MediaPlayer2`, and two proxies per player (its root and its player interface) on
/// GIO's cached properties. Each change rebuilds the snapshot. While positions are followed, a
/// player's is read when it starts, seeks, changes status, track or rate; the service counts on
/// from there. Stopping drops every proxy and abandons what is being made or read, and keeps the
/// snapshot.
class Mpris final : public Backend, public std::enable_shared_from_this<Mpris> {
public:
    /// How long a request waits for the players to be known.
    static constexpr std::chrono::milliseconds kReadyWithin = platform::dbus::kTimeout;

    [[nodiscard]] static std::shared_ptr<Mpris> make(core::Scheduler& scheduler,
                                                     platform::dbus::Bus bus);
    ~Mpris() override;

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    void follow(const Follow& follow) override;
    [[nodiscard]] Snapshot snapshot() const override { return snapshot_; }
    [[nodiscard]] Write send(Request request) override;

    [[nodiscard]] bool following() const noexcept { return session_ != nullptr; }
    /// Opens a player the bus has listed or announced, unless it is here or on its way. Public
    /// for tests that list a name the bus no longer has.
    void add_player(const std::string& name);
    /// The ids of the players with proxies, for tests.
    [[nodiscard]] std::vector<std::string> player_ids() const;
    /// A player's player-interface proxy, for tests that check it is freed.
    [[nodiscard]] platform::dbus::Proxy player_proxy(const std::string& id) const;

private:
    /// One player's two proxies, and what listens to them.
    struct Entry {
        Entry(platform::dbus::WatchedProxy root_proxy, platform::dbus::WatchedProxy player_proxy)
            : root(std::move(root_proxy)), player(std::move(player_proxy)) {}

        platform::dbus::WatchedProxy root;
        platform::dbus::WatchedProxy player;
        /// Read while positions are followed.
        std::optional<Position> position;
        /// How fast `position` was counting on when it was read: the rate while playing, else 0.
        double counted_rate = 0.0;
        /// The read of the position in flight; the entry's going, or the next read, abandons it.
        std::unique_ptr<core::TaskScope> reading;

        [[nodiscard]] Player to_player() const;
        [[nodiscard]] double rate_now() const;
        void set_position(std::optional<Position> read);
        void reanchor(core::Clock::time_point now);
    };

    /// What exists only while followed: dropping it drops the connection and every proxy,
    /// abandons what is being made or read, and fails the requests waiting at its gate.
    struct Session {
        Session() : ready(std::make_shared<core::ReadyGate>()) {}
        ~Session();
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        /// Open once the players present at the start are known and their proxies made.
        std::shared_ptr<core::ReadyGate> ready;
        platform::dbus::Connection connection;
        std::unique_ptr<platform::dbus::NamespaceWatch> names;
        std::map<std::string, Entry> players;
        /// Players whose proxies are being made; a player gone or replaced abandons its task.
        std::map<std::string, std::unique_ptr<core::TaskScope>> arriving;
        /// The names have been listed.
        bool listed = false;
        /// Connecting to the bus.
        core::TaskScope connecting;
    };

    Mpris(core::Scheduler& scheduler, platform::dbus::Bus bus)
        : scheduler_(scheduler), bus_(std::move(bus)) {}

    // The session (mpris.cpp).
    void start();
    void stop();
    void connected(platform::dbus::Connection connection);
    void unreachable(const std::string& reason);
    void owner_changed(std::string_view name, bool had_owner, bool has_owner);
    void settle();
    void refresh();
    static core::Task<void> connect(std::stop_token stop, std::weak_ptr<Mpris> weak,
                                    core::Scheduler* scheduler, platform::dbus::Bus bus);

    // The players and their positions (players.cpp).
    void arrived(const std::string& name, std::optional<Entry> made);
    void sync_position(const std::string& name);
    void position_read(const std::string& name, std::optional<Position> position);
    void follow_position(bool on);
    void properties_moved(const std::string& name,
                          const Gio::DBus::Proxy::MapChangedProperties& changed);
    [[nodiscard]] Entry* entry(const std::string& name);
    static core::Task<void> open(std::stop_token stop, std::weak_ptr<Mpris> weak,
                                 core::Scheduler* scheduler, platform::dbus::Connection connection,
                                 std::string name);
    static core::Task<void> read_position(std::stop_token stop, std::weak_ptr<Mpris> weak,
                                          core::Scheduler* scheduler, std::string name,
                                          platform::dbus::Proxy player);

    // What a request asks of a player (requests.cpp).
    static core::Task<void> run(std::weak_ptr<Mpris> weak, core::Scheduler* scheduler,
                                std::shared_ptr<core::ReadyGate> ready, Request request);
    static core::Task<void> ask(core::Scheduler* scheduler, platform::dbus::Proxy root,
                                platform::dbus::Proxy player, Request request);

    core::Scheduler& scheduler_;
    platform::dbus::Bus bus_;
    Follow follow_;
    std::unique_ptr<Session> session_;
    Current current_;
    Snapshot snapshot_;
    Notifier notifier_;
};

} // namespace lunebar::services::media
