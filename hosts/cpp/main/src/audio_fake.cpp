#include "audio_fake.hpp"

#include "lunebar/services/audio/service.hpp"

#include <algorithm>
#include <format>

namespace lunebar::app {

using contract::Value;
using namespace services::audio;

namespace {

std::optional<std::string> text(const Value& value, std::string_view key) {
    const auto field = value.get(key).as_str();
    return field ? std::optional(std::string(*field)) : std::nullopt;
}

Port port_of(const Value& value) {
    Port port;
    port.id = text(value, "id").value_or("");
    port.name = text(value, "name").value_or("");
    port.available = value.get("available").as_bool().value_or(true);
    port.kind = text(value, "kind");
    return port;
}

Device device_of(const Value& value) {
    Device device;
    device.id = text(value, "id").value_or("");
    device.name = text(value, "name").value_or(device.id);
    device.short_name = text(value, "short_name").value_or(device.name);
    device.icon = text(value, "icon");
    device.form_factor = text(value, "form_factor");
    device.volume = value.get("volume").as_f64();
    device.muted = value.get("muted").as_bool().value_or(false);
    for (const auto& port : value.get("ports").items()) {
        device.ports.push_back(port_of(port));
    }
    device.port = text(value, "port");
    return device;
}

Stream stream_of(const Value& value) {
    Stream stream;
    const auto id = value.get("id").as_i64().value_or(0);
    stream.id = id >= 0 ? static_cast<std::uint32_t>(id) : 0;
    stream.app = text(value, "app");
    stream.app_id = text(value, "app_id");
    stream.title = text(value, "title");
    stream.volume = value.get("volume").as_f64();
    stream.muted = value.get("muted").as_bool().value_or(false);
    stream.device = text(value, "device");
    return stream;
}

} // namespace

Snapshot audio_snapshot_of(const Value& value) {
    Snapshot snapshot;
    snapshot.available = value.get("available").as_bool().value_or(true);
    snapshot.default_sink = text(value, "default_sink");
    snapshot.default_source = text(value, "default_source");
    for (const auto& sink : value.get("sinks").items()) {
        snapshot.sinks.push_back(device_of(sink));
    }
    for (const auto& source : value.get("sources").items()) {
        snapshot.sources.push_back(device_of(source));
    }
    for (const auto& stream : value.get("streams").items()) {
        snapshot.streams.push_back(stream_of(stream));
    }
    for (const auto& recording : value.get("recordings").items()) {
        snapshot.recordings.push_back(stream_of(recording));
    }
    return snapshot;
}

void AudioFake::set(const Value& snapshot) {
    fake_->set(audio_snapshot_of(snapshot));
    if (!std::exchange(installed_, true)) {
        registry_.typed<AudioService>("audio")->use_backend(fake_);
    }
}

bool AudioFake::set_on_follow(const Value& snapshot) {
    fake_->set_on_follow(audio_snapshot_of(snapshot));
    return true;
}

Value AudioFake::take_requests() {
    contract::ValueArray requests;
    for (const auto& request : fake_->take_requests()) {
        requests.emplace_back(describe(request));
    }
    return Value::array(std::move(requests));
}

Value AudioFake::following() {
    const auto& follow = fake_->following();
    return Value::object({{"devices", Value(follow.devices)}, {"streams", Value(follow.streams)}});
}

} // namespace lunebar::app
