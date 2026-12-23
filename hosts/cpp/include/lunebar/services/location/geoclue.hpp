#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/services/location/snapshot.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>

namespace lunebar::services::location {

/// A GeoClue client: asks the manager for one, names itself `lunebar` at city accuracy with a 1 km
/// distance threshold, and reads each location `LocationUpdated` points at once it is started.
/// Calls may start GeoClue by D-Bus activation, the one service that may be started.
class Client : public std::enable_shared_from_this<Client> {
public:
    using OnFix = std::function<void(Fix)>;

    /// A client on `connection`, not yet started; `on_fix` gets each location once it is. The
    /// error is GeoClue's (not installed) or the bus's.
    [[nodiscard]] static core::Task<std::shared_ptr<Client>>
    make(core::Scheduler& scheduler, platform::dbus::Connection connection, OnFix on_fix,
         std::stop_token stop);
    ~Client();

    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    /// Starts locating. GeoClue may take as long as an agent takes to decide; the error is its
    /// refusal or the bus's.
    [[nodiscard]] core::Task<void> start(std::stop_token stop) const;

    /// Stops locating, without waiting for the answer. A `Stop` while GeoClue is still deciding
    /// about a `Start` doesn't cancel it: stop again once that answers.
    void stop() const;

private:
    Client(core::Scheduler& scheduler, platform::dbus::Connection connection, std::string path,
           OnFix on_fix);

    void follow();
    void location_updated(const std::string& location);

    static core::Task<void> read(std::stop_token stop, std::weak_ptr<Client> weak,
                                 core::Scheduler* scheduler, platform::dbus::Connection connection,
                                 std::string location, std::uint64_t number);

    core::Scheduler& scheduler_;
    platform::dbus::Connection connection_;
    std::string path_;
    OnFix on_fix_;
    unsigned subscription_ = 0;
    /// Each `LocationUpdated` starts a read; one that ends after a later one started is dropped.
    std::uint64_t latest_ = 0;
    core::TaskScope reads_;
};

} // namespace lunebar::services::location
