#include "sensors_fake.hpp"

#include "lunebar/services/sensors/service.hpp"

#include <algorithm>

namespace lunebar::app {

using contract::Value;
using namespace services::sensors;

namespace {

std::string text(const Value& value, std::string_view key) {
    return std::string(value.get(key).as_str().value_or(""));
}

Reading reading_of(const Value& value) {
    const auto name = value.get("kind").as_str();
    const auto* const kind =
        std::ranges::find_if(kKinds, [&](Kind each) { return name == name_of(each); });
    return {.id = text(value, "id"),
            .chip = text(value, "chip"),
            .label = text(value, "label"),
            .kind = kind != std::end(kKinds) ? *kind : Kind::Temperature,
            .value = value.get("value").as_f64().value_or(0.0),
            .high = value.get("high").as_f64(),
            .critical = value.get("critical").as_f64()};
}

} // namespace

Snapshot sensors_snapshot_of(const Value& value) {
    Snapshot snapshot;
    for (const auto& reading : value.get("readings").items()) {
        snapshot.readings.push_back(reading_of(reading));
    }
    return snapshot;
}

void SensorsFake::set(const Value& snapshot) {
    fake_->set(sensors_snapshot_of(snapshot));
    if (!std::exchange(installed_, true)) {
        registry_.typed<SensorsService>("sensors")->use_backend(fake_);
    }
}

Value SensorsFake::take_requests() {
    contract::ValueArray intervals;
    for (const auto every : fake_->take_requests()) {
        intervals.emplace_back(every);
    }
    return Value::array(std::move(intervals));
}

Value SensorsFake::following() {
    return {fake_->following()};
}

} // namespace lunebar::app
