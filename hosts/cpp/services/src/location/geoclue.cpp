#include "lunebar/services/location/geoclue.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/variant.hpp"

#include <chrono>
#include <cmath>

namespace lunebar::services::location {

namespace dbus = platform::dbus;
using namespace std::chrono_literals;

namespace {

constexpr auto kName = "org.freedesktop.GeoClue2";
constexpr auto kManagerPath = "/org/freedesktop/GeoClue2/Manager";
constexpr auto kManager = "org.freedesktop.GeoClue2.Manager";
constexpr auto kClient = "org.freedesktop.GeoClue2.Client";
constexpr auto kLocation = "org.freedesktop.GeoClue2.Location";
constexpr auto kProperties = "org.freedesktop.DBus.Properties";
/// `GCLUE_ACCURACY_LEVEL_CITY`.
constexpr std::uint32_t kCity = 4;
/// Metres a fix must move before GeoClue reports it, so Wi-Fi drift doesn't refetch a forecast.
constexpr std::uint32_t kDistanceThreshold = 1000;
/// GeoClue holds `Start` while its agent asks the person; the locator gives up long before.
constexpr auto kStartLimit = 60s;

using Variants = std::vector<Glib::VariantBase>;

// May start GeoClue: it starts on demand.
core::Task<Glib::VariantContainerBase> ask(core::Scheduler& scheduler, dbus::Connection connection,
                                           dbus::Object at, std::string method,
                                           Glib::VariantContainerBase params, std::stop_token stop,
                                           std::chrono::milliseconds limit = dbus::kTimeout) {
    co_return co_await dbus::call(scheduler, std::move(connection), std::move(at),
                                  std::move(method), std::move(params), dbus::CallMode::Starting,
                                  std::move(stop), limit);
}

template <typename Type>
core::Task<void> set(core::Scheduler& scheduler, dbus::Connection connection, std::string path,
                     std::string property, Type value, std::stop_token stop) {
    const auto params = Glib::VariantContainerBase::create_tuple(
        Variants{Glib::Variant<Glib::ustring>::create(kClient),
                 Glib::Variant<Glib::ustring>::create(property),
                 Glib::Variant<Glib::VariantBase>::create(Glib::Variant<Type>::create(value))});
    (void)co_await ask(scheduler, std::move(connection),
                       {.name = kName, .path = std::move(path), .iface = kProperties}, "Set",
                       params, std::move(stop));
}

std::optional<double> number(const dbus::Json& properties, const char* name) {
    const auto found = properties.find(name);
    return found != properties.end() && found->is_number() ? std::optional(found->get<double>())
                                                           : std::nullopt;
}

// The location object's properties as a fix.
core::Task<Fix> fix_at(core::Scheduler& scheduler, dbus::Connection connection, std::string path,
                       std::stop_token stop) {
    const auto reply = co_await ask(
        scheduler, std::move(connection),
        {.name = kName, .path = std::move(path), .iface = kProperties}, "GetAll",
        Glib::VariantContainerBase::create_tuple(Glib::Variant<Glib::ustring>::create(kLocation)),
        std::move(stop));
    const auto properties = dbus::to_json(reply.get_child(0).gobj());
    const auto latitude = number(properties, "Latitude");
    const auto longitude = number(properties, "Longitude");
    if (!latitude || !longitude) {
        throw core::Error::failed(latitude ? "no longitude" : "no latitude");
    }
    // GeoClue says -1 when it doesn't know.
    auto accuracy = number(properties, "Accuracy");
    if (accuracy && (!std::isfinite(*accuracy) || *accuracy <= 0.0)) {
        accuracy.reset();
    }
    co_return Fix{.latitude = *latitude,
                  .longitude = *longitude,
                  .accuracy = accuracy,
                  .origin = Origin::GeoClue};
}

} // namespace

Client::Client(core::Scheduler& scheduler, dbus::Connection connection, std::string path,
               OnFix on_fix)
    : scheduler_(scheduler), connection_(std::move(connection)), path_(std::move(path)),
      on_fix_(std::move(on_fix)) {
}

Client::~Client() {
    connection_->signal_unsubscribe(subscription_);
}

core::Task<std::shared_ptr<Client>> Client::make(core::Scheduler& scheduler,
                                                 dbus::Connection connection, OnFix on_fix,
                                                 std::stop_token stop) {
    const auto reply = co_await ask(scheduler, connection,
                                    {.name = kName, .path = kManagerPath, .iface = kManager},
                                    "GetClient", {}, stop);
    Glib::Variant<Glib::DBusObjectPathString> created;
    reply.get_child(created, 0);
    const std::string path = created.get();
    co_await set<Glib::ustring>(scheduler, connection, path, "DesktopId", "lunebar", stop);
    co_await set<std::uint32_t>(scheduler, connection, path, "RequestedAccuracyLevel", kCity, stop);
    co_await set<std::uint32_t>(scheduler, connection, path, "DistanceThreshold",
                                kDistanceThreshold, stop);
    std::shared_ptr<Client> client(
        new Client(scheduler, std::move(connection), path, std::move(on_fix)));
    client->follow();
    co_return client;
}

core::Task<void> Client::start(std::stop_token stop) const {
    (void)co_await ask(scheduler_, connection_, {.name = kName, .path = path_, .iface = kClient},
                       "Start", {}, std::move(stop), kStartLimit);
}

void Client::stop() const {
    connection_->call(
        path_, kClient, "Stop", {},
        [connection = connection_](const Glib::RefPtr<Gio::AsyncResult>& result) {
            try {
                connection->call_finish(result);
            } catch (const Glib::Error& error) {
                core::log_debug("location", "GeoClue didn't stop: {}", error.what());
            }
        },
        kName, static_cast<int>(dbus::kTimeout.count()));
}

void Client::follow() {
    subscription_ = connection_->signal_subscribe(
        [weak = weak_from_this()](const dbus::Connection&, const Glib::ustring&,
                                  const Glib::ustring&, const Glib::ustring&, const Glib::ustring&,
                                  const Glib::VariantContainerBase& parameters) {
            const auto self = weak.lock();
            if (!self || parameters.get_n_children() != 2) {
                return;
            }
            Glib::Variant<Glib::DBusObjectPathString> location;
            parameters.get_child(location, 1);
            self->location_updated(location.get());
        },
        kName, kClient, "LocationUpdated", path_);
}

// Each `LocationUpdated` names a new location object.
void Client::location_updated(const std::string& location) {
    reads_.spawn(&Client::read, weak_from_this(), &scheduler_, connection_, location, ++latest_);
}

core::Task<void> Client::read(std::stop_token stop, std::weak_ptr<Client> weak,
                              core::Scheduler* scheduler, dbus::Connection connection,
                              std::string location, std::uint64_t number) {
    std::optional<Fix> fix;
    try {
        fix = co_await fix_at(*scheduler, std::move(connection), std::move(location), stop);
    } catch (const core::Error& error) {
        if (!stop.stop_requested()) {
            core::log_warn("location", "GeoClue's location: {}", error.what());
        }
    }
    if (const auto self = weak.lock(); self && fix && self->latest_ == number) {
        self->on_fix_(*fix);
    }
}

} // namespace lunebar::services::location
