#include "brightness_fake.hpp"

#include "lunebar/services/brightness/service.hpp"

#include <algorithm>
#include <cmath>

namespace lunebar::app {

using contract::Value;
using namespace services::brightness;

namespace {

std::string text(const Value& value, std::string_view key) {
    return std::string(value.get(key).as_str().value_or(""));
}

Display display_of(const Value& value) {
    Display display;
    display.id = text(value, "id");
    display.name = text(value, "name");
    display.kind = value.get("kind").as_str() == "ddc" ? Kind::Ddc : Kind::Backlight;
    if (const auto level = value.get("level").as_f64()) {
        display.level = static_cast<std::uint32_t>(std::clamp(std::round(*level), 0.0, 100.0));
    }
    if (const auto output = value.get("output").as_str()) {
        display.output = std::string(*output);
    }
    return display;
}

} // namespace

Snapshot brightness_snapshot_of(const Value& value) {
    Snapshot snapshot;
    for (const auto& display : value.get("displays").items()) {
        snapshot.displays.push_back(display_of(display));
    }
    return snapshot;
}

void BrightnessFake::set(const Value& snapshot) {
    fake_->set(brightness_snapshot_of(snapshot));
    if (!std::exchange(installed_, true)) {
        registry_.typed<BrightnessService>("brightness")->use_backend(fake_);
    }
}

bool BrightnessFake::set_on_follow(const Value& snapshot) {
    fake_->set_on_follow(brightness_snapshot_of(snapshot));
    return true;
}

Value BrightnessFake::take_requests() {
    contract::ValueArray requests;
    for (auto& [id, level] : fake_->take_requests()) {
        requests.push_back(Value::array({Value(std::move(id)), Value(std::int64_t{level})}));
    }
    return Value::array(std::move(requests));
}

Value BrightnessFake::following() {
    const auto& follow = fake_->following();
    return Value::object({{"levels", Value(follow.levels)}, {"live", Value(follow.live)}});
}

} // namespace lunebar::app
