#include "lunebar/services/audio/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/audio/pulse.hpp"
#include "lunebar/services/audio/writes.hpp"
#include "lunebar/services/options.hpp"

#include "values.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>

namespace lunebar::services::audio {

using contract::HostError;
using contract::Value;

namespace {

Follow follow_of(const Feeds& feeds) {
    return {.devices = feeds.running("devices"), .streams = feeds.running("streams")};
}

std::string_view feed_of(const Target& target) {
    return target.kind == Kind::Sink || target.kind == Kind::Source ? "devices" : "streams";
}

// The setter's key for a part of a target: `<kind><part><name or index>`.
std::string key_of(const Target& target, Part part) {
    const auto where = target.kind == Kind::Sink || target.kind == Kind::Source
                           ? target.name
                           : std::to_string(target.index);
    return std::format("{}{}{}", static_cast<int>(target.kind), static_cast<int>(part), where);
}

WriteTarget target_of(const std::string& key) {
    const auto kind = static_cast<Kind>(key[0] - '0');
    const auto part = static_cast<Part>(key[1] - '0');
    const auto where = key.substr(2);
    if (kind == Kind::Sink || kind == Kind::Source) {
        return {.target = {kind, where, 0}, .part = part};
    }
    std::uint32_t index = 0;
    std::from_chars(where.data(), where.data() + where.size(), index);
    return {.target = {kind, {}, index}, .part = part};
}

Request request_of(const WriteTarget& write, const Value& value) {
    switch (write.part) {
    case Part::Volume:
        return Request::set_volume(write.target, value.as_f64().value_or(0.0));
    case Part::Muted:
        return Request::mute(write.target, value.as_bool().value_or(false));
    case Part::Port:
        return Request::port(write.target, std::string(value.as_str().value_or("")));
    }
    return {};
}

std::string id_arg(std::string_view method, std::span<const Value> args, std::size_t at) {
    const auto id = at < args.size() ? args[at].as_str() : std::nullopt;
    if (!id) {
        throw HostError::invalid(
            std::format("audio: {}: argument {} must be an id", method, at + 1));
    }
    return std::string(*id);
}

std::expected<double, std::string> max_volume_of(std::string_view name, const Value& value) {
    if (name != "max_volume") {
        return std::unexpected("not an option");
    }
    const auto level = value.as_f64();
    if (!level || !std::isfinite(*level) || *level < 0.0) {
        return std::unexpected("a percentage, such as 150");
    }
    return *level;
}

} // namespace

std::shared_ptr<AudioService> AudioService::make(core::Scheduler& scheduler,
                                                 std::shared_ptr<Backend> backend) {
    const std::shared_ptr<AudioService> service(new AudioService());
    service->backend_ = backend;
    service->backed_ = Backed<Snapshot, Follow>::make(
        scheduler, contract::services::tables::kAudio, std::move(backend), follow_of,
        [max = service->max_volume_](const Snapshot& snapshot) {
            return values_of(snapshot, *max);
        });
    // Each coalesced write becomes one request to the current backend.
    service->setter_ = Setter::make(
        "audio", [weak = std::weak_ptr(service)](const std::string& key, const Value& value) {
            const auto self = weak.lock();
            return self ? self->backend_->send(request_of(target_of(key), value)) : nothing_sent();
        });
    return service;
}

void AudioService::use_backend(std::shared_ptr<Backend> backend) {
    backend_ = backend;
    backed_->use_backend(std::move(backend));
}

void AudioService::send(const Request& request, std::string_view feed) {
    backed_->feeds()->touch(feed);
    setter_->send_logged(describe(request), backend_->send(request));
}

Value AudioService::call(std::string_view method, std::span<const Value> args) {
    if (method == "make_default_sink") {
        send(Request::make_default(Target::sink(id_arg(method, args, 0))), "devices");
    } else if (method == "make_default_source") {
        send(Request::make_default(Target::source(id_arg(method, args, 0))), "devices");
    } else if (method == "move_stream" || method == "move_recording") {
        const auto& stream = args.empty() ? Value() : args[0];
        const auto target = stream_target(method == "move_stream", stream, method);
        send(Request::move(target, id_arg(method, args, 1)), "streams");
    } else {
        throw HostError::invalid(std::format("audio: no method '{}'", method));
    }
    return {};
}

void AudioService::write(std::optional<std::string_view> list, const Value& id,
                         std::string_view field, const Value& value) {
    const auto snapshot = backend_->snapshot();
    const auto write = write_target(snapshot, list, id, field);
    const auto checked_value = checked(write.part, value, *max_volume_);
    if (!checked_value) {
        throw HostError::invalid(std::format("audio: {}: {}", field, expected(write.part)));
    }
    backed_->feeds()->touch(feed_of(write.target));
    setter_->write(key_of(write.target, write.part), *checked_value,
                   current(snapshot, write.target, write.part));
}

std::expected<void, std::string> AudioService::set_option(std::string_view name,
                                                          const Value& value) {
    const auto max = max_volume_of(name, value);
    if (!max) {
        return std::unexpected(max.error());
    }
    *max_volume_ = *max;
    backed_->refresh();
    return {};
}

void AudioService::reset_option(std::string_view /*name*/) {
    if (std::exchange(*max_volume_, kDefaultMaxVolume) != kDefaultMaxVolume) {
        backed_->refresh();
    }
}

std::expected<void, std::string> AudioService::check_option(std::string_view name,
                                                            const Value& value) {
    return max_volume_of(name, value).transform([](double) {});
}

ServiceSpec spec(core::Scheduler& scheduler) {
    return {.name = "audio",
            .options = {"max_volume"},
            .check = AudioService::check_option,
            .lingers = true,
            .make = [&scheduler]() -> std::shared_ptr<Service> {
                return AudioService::make(
                    scheduler, Pulse::make(scheduler, [](Pulse::Connection::Events events) {
                        return Pulse::Connection::open(std::move(events));
                    }));
            }};
}

} // namespace lunebar::services::audio
