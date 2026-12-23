#pragma once

#include "lunebar/core/files.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/services/location/geoclue.hpp"
#include "lunebar/services/location/snapshot.hpp"

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace lunebar::services::location {

/// What the locator reads; tests point it at a bus and files of their own.
struct Settings {
    platform::dbus::Bus bus;
    /// The local zone's IANA name; runs on the pool.
    std::function<std::optional<std::string>()> zone;
    std::filesystem::path tzdata;
    /// The file whose changes mean the zone may have changed.
    std::string localtime;
    /// How long GeoClue has for its first fix.
    std::chrono::milliseconds timeout{0};

    /// The system's: the system bus, `TZ` or `/etc/localtime`, tzdata in `TZDIR`.
    [[nodiscard]] static Settings system();
};

/// The location backend. While followed, a GeoClue client and the time zone's city, read again
/// when `/etc/localtime` changes. GeoClue's fix wins; the time zone answers once GeoClue has
/// failed, refused, or not fixed within the timeout. Until one of them answers nothing is
/// published. Stopping stops the client and keeps the snapshot; what was in flight is abandoned.
class Locator final : public Backend, public std::enable_shared_from_this<Locator> {
public:
    [[nodiscard]] static std::shared_ptr<Locator> make(core::Scheduler& scheduler,
                                                       core::ThreadPool& pool,
                                                       core::FileWatcher& watcher,
                                                       Settings settings);
    ~Locator() override;

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    void follow(const bool& follow) override;
    [[nodiscard]] Snapshot snapshot() const override { return snapshot_; }

private:
    /// What exists only while followed. A task that outlives it holds a `weak_ptr` to it, and
    /// finds `stopped` set.
    struct Session {
        bool stopped = false;
        bool gave_up = false;
        std::optional<core::ScopedTimer> timeout;
        std::unique_ptr<core::FileWatch> watch;
        /// Making the client, until it is asked to start.
        core::TaskScope making;
        /// The latest read of the zone: a newer read replaces an older one.
        std::unique_ptr<core::TaskScope> zone_read;
        /// The client while its `Start` is in flight, which another task waits for.
        std::shared_ptr<Client> starting;
        std::shared_ptr<Client> client;
        std::optional<Fix> geoclue;
        /// Nothing until the first read; then the zone's city, if it has one.
        std::optional<Snapshot> zone;
    };
    /// The locator and the session a task started for, while that session is still going.
    struct Live {
        std::shared_ptr<Locator> locator;
        std::shared_ptr<Session> session;
    };

    Locator(core::Scheduler& scheduler, core::ThreadPool& pool, core::FileWatcher& watcher,
            Settings settings)
        : scheduler_(scheduler), pool_(pool), watcher_(watcher), settings_(std::move(settings)) {}

    [[nodiscard]] static std::optional<Live> live(const std::weak_ptr<Locator>& locator,
                                                  const std::weak_ptr<Session>& session);

    void start();
    void stop();
    void start_geoclue();
    void start_client(const std::shared_ptr<Session>& session, std::shared_ptr<Client> client);
    void watch_zone();
    void read_zone();
    void geoclue_failed(Session& session, const std::string& reason);
    void fixed(Session& session, Fix fix);
    void give_up(Session& session);
    void decide(const Session& session);
    void publish(Snapshot snapshot);

    static core::Task<void> make_client(std::stop_token stop, std::weak_ptr<Locator> locator,
                                        std::weak_ptr<Session> session, core::Scheduler* scheduler,
                                        platform::dbus::Bus bus);
    static core::Task<void> run_start(std::stop_token stop, std::weak_ptr<Locator> locator,
                                      std::weak_ptr<Session> session,
                                      std::shared_ptr<Client> client);
    static core::Task<void> read_city(std::stop_token stop, std::weak_ptr<Locator> locator,
                                      std::weak_ptr<Session> session, core::Scheduler* scheduler,
                                      core::ThreadPool* pool,
                                      std::function<std::optional<std::string>()> zone,
                                      std::filesystem::path tzdata);

    core::Scheduler& scheduler_;
    core::ThreadPool& pool_;
    core::FileWatcher& watcher_;
    Settings settings_;
    std::shared_ptr<Session> session_;
    Snapshot snapshot_;
    Notifier notifier_;
    /// The `Start` calls, which outlive their session: a `Start` answered after the stop is
    /// followed by another `Stop`.
    core::TaskScope starts_;
};

} // namespace lunebar::services::location
