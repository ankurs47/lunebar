#include "location_fake.hpp"

#include "lunebar/services/location/service.hpp"

#include "fake_fields.hpp"

namespace lunebar::app {

using contract::Value;
using namespace services::location;

Snapshot location_snapshot_of(const Value& value) {
    const auto latitude = value.get("latitude").as_f64();
    const auto longitude = value.get("longitude").as_f64();
    if (!latitude || !longitude) {
        return std::nullopt;
    }
    return Fix{.latitude = *latitude,
               .longitude = *longitude,
               .accuracy = value.get("accuracy").as_f64(),
               .origin = text(value, "source") == "time_zone" ? Origin::TimeZone : Origin::GeoClue};
}

void LocationFake::set(const Value& snapshot) {
    fake_->set(location_snapshot_of(snapshot));
    if (!std::exchange(installed_, true)) {
        registry_.typed<LocationService>("location")->use_backend(fake_);
    }
}

Value LocationFake::following() {
    return {fake_->following()};
}

} // namespace lunebar::app
