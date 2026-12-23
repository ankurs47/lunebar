#include "lunebar/services/location/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/services/location/locator.hpp"

namespace lunebar::services::location {

using contract::Value;

namespace {

// The fields' values in the table's order: all neutral without a location.
std::vector<Value> values_of(const Snapshot& snapshot) {
    if (!snapshot) {
        return {Value(false), Value(), Value(), Value(), Value()};
    }
    return {Value(true), Value(snapshot->latitude), Value(snapshot->longitude),
            snapshot->accuracy ? Value(*snapshot->accuracy) : Value(),
            Value(std::string(name_of(snapshot->origin)))};
}

} // namespace

std::shared_ptr<LocationService> LocationService::make(core::Scheduler& scheduler,
                                                       std::shared_ptr<Backend> backend) {
    const std::shared_ptr<LocationService> service(new LocationService());
    service->backed_ = Backed<Snapshot, bool>::make(
        scheduler, contract::services::tables::kLocation, std::move(backend),
        [](const Feeds& feeds) { return feeds.running("location"); }, values_of);
    return service;
}

ServiceSpec spec(core::Scheduler& scheduler, core::ThreadPool& pool, core::FileWatcher& watcher) {
    return {.name = "location",
            .options = {},
            .check = [](std::string_view, const Value&) -> std::expected<void, std::string> {
                return std::unexpected("not an option");
            },
            .lingers = true,
            .make = [&scheduler, &pool, &watcher]() -> std::shared_ptr<Service> {
                return LocationService::make(
                    scheduler, Locator::make(scheduler, pool, watcher, Settings::system()));
            }};
}

} // namespace lunebar::services::location
