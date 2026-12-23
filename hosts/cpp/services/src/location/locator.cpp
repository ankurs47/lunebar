#include "lunebar/services/location/locator.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/services/location/time_zone.hpp"

#include <utility>

namespace lunebar::services::location {

using namespace std::chrono_literals;

Settings Settings::system() {
    const auto environment = core::process_environment();
    std::string localtime = "/etc/localtime";
    return {.bus = platform::dbus::Bus::system(),
            .zone = [environment, localtime] { return local_zone(environment, localtime); },
            .tzdata = tzdata_dir(environment),
            .localtime = localtime,
            .timeout = 10s};
}

std::shared_ptr<Locator> Locator::make(core::Scheduler& scheduler, core::ThreadPool& pool,
                                       core::FileWatcher& watcher, Settings settings) {
    return std::shared_ptr<Locator>(new Locator(scheduler, pool, watcher, std::move(settings)));
}

Locator::~Locator() {
    if (session_) {
        stop();
    }
}

std::optional<Locator::Live> Locator::live(const std::weak_ptr<Locator>& locator,
                                           const std::weak_ptr<Session>& session) {
    auto found = Live{.locator = locator.lock(), .session = session.lock()};
    if (!found.locator || !found.session || found.session->stopped) {
        return std::nullopt;
    }
    return found;
}

void Locator::follow(const bool& follow) {
    if (follow && !session_) {
        start();
    } else if (!follow && session_) {
        stop();
    }
}

void Locator::start() {
    session_ = std::make_shared<Session>();
    session_->timeout.emplace(
        scheduler_, scheduler_.after(settings_.timeout, [weak = weak_from_this(),
                                                         mine = std::weak_ptr(session_)] {
            if (const auto now = live(weak, mine)) {
                core::log_info("location", "no fix from GeoClue yet; using the time zone");
                now->locator->give_up(*now->session);
            }
        }));
    watch_zone();
    read_zone();
    start_geoclue();
}

// The session is freed a turn later: this may be called from a notification of its own client.
void Locator::stop() {
    auto session = std::exchange(session_, nullptr);
    session->stopped = true;
    // At once: GeoClue may still be deciding about the `Start`, which the `Stop` doesn't cancel.
    for (const auto& client : {session->starting, session->client}) {
        if (client) {
            client->stop();
        }
    }
    scheduler_.post([session = std::move(session)] {});
}

void Locator::start_geoclue() {
    session_->making.spawn(&Locator::make_client, weak_from_this(), std::weak_ptr(session_),
                           &scheduler_, settings_.bus);
}

core::Task<void> Locator::make_client(std::stop_token stop, std::weak_ptr<Locator> locator,
                                      std::weak_ptr<Session> session, core::Scheduler* scheduler,
                                      platform::dbus::Bus bus) {
    std::shared_ptr<Client> client;
    std::string failure;
    try {
        const auto connection = co_await bus.connect(*scheduler, stop);
        const auto on_fix = [locator, session](Fix fix) {
            if (const auto now = live(locator, session)) {
                now->locator->fixed(*now->session, fix);
            }
        };
        client = co_await Client::make(*scheduler, connection, on_fix, stop);
    } catch (const core::Error& error) {
        failure = error.what();
    }
    if (stop.stop_requested()) {
        co_return;
    }
    const auto now = live(locator, session);
    if (!now) {
        if (client) {
            client->stop();
        }
    } else if (client) {
        now->locator->start_client(now->session, std::move(client));
    } else {
        now->locator->geoclue_failed(*now->session, failure);
    }
}

void Locator::start_client(const std::shared_ptr<Session>& session,
                           std::shared_ptr<Client> client) {
    session->starting = client;
    starts_.spawn(&Locator::run_start, weak_from_this(), std::weak_ptr(session), std::move(client));
}

// Not tied to the session: a `Start` answered after `stop()` is followed by another `Stop`.
core::Task<void> Locator::run_start(std::stop_token stop, std::weak_ptr<Locator> locator,
                                    std::weak_ptr<Session> session,
                                    std::shared_ptr<Client> client) {
    bool started = false;
    std::string failure;
    try {
        co_await client->start(stop);
        started = true;
    } catch (const core::Error& error) {
        failure = error.what();
    }
    const auto now = live(locator, session);
    // GeoClue gives one client to every session of this connection: once a later session is
    // going, this `Start` was answered for it too, and a `Stop` would end its updates.
    const auto owner = locator.lock();
    const bool superseded = !now && owner && owner->session_;
    if ((!now || !started) && !superseded) {
        client->stop();
    }
    if (now) {
        now->session->starting.reset();
        if (started) {
            now->session->client = std::move(client);
        } else {
            now->locator->geoclue_failed(*now->session, failure);
        }
    }
}

void Locator::geoclue_failed(Session& session, const std::string& reason) {
    core::log_info("location", "GeoClue: {}; using the time zone", reason);
    give_up(session);
}

void Locator::fixed(Session& session, Fix fix) {
    session.timeout.reset();
    session.geoclue = fix;
    decide(session);
}

void Locator::give_up(Session& session) {
    session.timeout.reset();
    session.gave_up = true;
    decide(session);
}

void Locator::watch_zone() {
    try {
        session_->watch = watcher_.watch(settings_.localtime,
                                         [weak = weak_from_this(), mine = std::weak_ptr(session_)] {
                                             if (const auto now = live(weak, mine)) {
                                                 now->locator->read_zone();
                                             }
                                         });
    } catch (const core::Error& error) {
        core::log_info("location", "can't watch {}: {}", settings_.localtime, error.what());
    }
}

// A blocking read on the pool; one that a later read overtakes is abandoned.
void Locator::read_zone() {
    session_->zone_read = std::make_unique<core::TaskScope>();
    session_->zone_read->spawn(&Locator::read_city, weak_from_this(), std::weak_ptr(session_),
                               &scheduler_, &pool_, settings_.zone, settings_.tzdata);
}

core::Task<void> Locator::read_city(std::stop_token stop, std::weak_ptr<Locator> locator,
                                    std::weak_ptr<Session> session, core::Scheduler* scheduler,
                                    core::ThreadPool* pool,
                                    std::function<std::optional<std::string>()> zone,
                                    std::filesystem::path tzdata) {
    std::optional<Coordinates> found;
    try {
        found = co_await pool->run(
            *scheduler, stop,
            [zone = std::move(zone), tzdata = std::move(tzdata)]() -> std::optional<Coordinates> {
                const auto name = zone();
                return name ? city_of(tzdata, *name) : std::nullopt;
            });
    } catch (const core::Error& error) {
        core::log_debug("location", "the zone's city wasn't read: {}", error.what());
    }
    const auto now = live(locator, session);
    if (!now || stop.stop_requested()) {
        co_return;
    }
    now->session->zone = found ? Snapshot(Fix{.latitude = found->latitude,
                                              .longitude = found->longitude,
                                              .accuracy = std::nullopt,
                                              .origin = Origin::TimeZone})
                               : Snapshot();
    now->locator->decide(*now->session);
}

// Publishes GeoClue's fix, else the zone's once GeoClue gave up; else nothing yet.
void Locator::decide(const Session& session) {
    if (session.geoclue) {
        publish(session.geoclue);
    } else if (session.zone && session.gave_up) {
        publish(*session.zone);
    }
}

// Nothing is told when it is what was published.
void Locator::publish(Snapshot snapshot) {
    if (snapshot == snapshot_) {
        return;
    }
    snapshot_ = snapshot;
    notifier_.notify();
}

} // namespace lunebar::services::location
