#pragma once

#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lunebar::services::audio {

struct Port {
    std::string id;
    std::string name;
    bool available = true;
    /// What it is (`headphones`, `speaker`, `hdmi`, ...), where the server knows.
    std::optional<std::string> kind;

    [[nodiscard]] bool operator==(const Port&) const = default;
};

/// Whether something is plugged into a device, as far as its ports tell. A device without ports
/// (network, virtual) is `Yes`; an optical output or a laptop's built-in mic can't tell.
enum class Plugged : unsigned char { Yes, Unknown, No };

/// A sink or source; `id` is its Pulse name.
struct Device {
    std::string id;
    std::string name;
    /// The server's nickname for it (PipeWire's `node.nick`), else `name`.
    std::string short_name;
    std::optional<std::string> icon;
    /// Its `device.form_factor`: `headphone`, `headset`, `speaker`, `tv`, ...
    std::optional<std::string> form_factor;
    std::optional<double> volume;
    bool muted = false;
    std::vector<Port> ports;
    std::optional<std::string> port;
    Plugged plugged = Plugged::Yes;

    [[nodiscard]] bool operator==(const Device&) const = default;
};

/// An app's playback or recording stream; `id` is its Pulse index.
struct Stream {
    std::uint32_t id = 0;
    std::optional<std::string> app;
    std::optional<std::string> app_id;
    std::optional<std::string> title;
    /// None for a stream with no volume of its own.
    std::optional<double> volume;
    bool muted = false;
    /// The sink or source it plays on or records from, by id.
    std::optional<std::string> device;

    [[nodiscard]] bool operator==(const Stream&) const = default;
};

/// What the server last told the backend. Kept while disconnected, so a feed that stops keeps its
/// values.
struct Snapshot {
    bool available = false;
    /// The default if it's listed, else the first listed.
    std::optional<std::string> default_sink;
    std::optional<std::string> default_source;
    /// By name, then id; monitor sources and unplugged devices left out.
    std::vector<Device> sinks;
    std::vector<Device> sources;
    /// In the order they appeared.
    std::vector<Stream> streams;
    /// Streams recording from a real source, not a monitor.
    std::vector<Stream> recordings;

    [[nodiscard]] bool operator==(const Snapshot&) const = default;
};

enum class Kind : unsigned char { Sink, Source, Stream, Recording };

/// What a request changes: a sink or source by its Pulse name, a stream or recording by index.
struct Target {
    Kind kind = Kind::Sink;
    std::string name;
    std::uint32_t index = 0;

    [[nodiscard]] static Target sink(std::string name) { return {Kind::Sink, std::move(name), 0}; }
    [[nodiscard]] static Target source(std::string name) {
        return {Kind::Source, std::move(name), 0};
    }
    [[nodiscard]] static Target stream(std::uint32_t index) { return {Kind::Stream, {}, index}; }
    [[nodiscard]] static Target recording(std::uint32_t index) {
        return {Kind::Recording, {}, index};
    }

    [[nodiscard]] auto operator<=>(const Target&) const = default;
};

struct Request {
    enum class Type : unsigned char { Volume, Mute, Port, MakeDefault, Move };

    Type type = Type::Volume;
    Target target;
    double volume = 0.0;
    bool muted = false;
    /// The port, or the sink or source a stream moves to.
    std::string text;

    [[nodiscard]] static Request set_volume(Target target, double percent) {
        auto request = of(Type::Volume, std::move(target));
        request.volume = percent;
        return request;
    }
    [[nodiscard]] static Request mute(Target target, bool muted) {
        auto request = of(Type::Mute, std::move(target));
        request.muted = muted;
        return request;
    }
    [[nodiscard]] static Request port(Target target, std::string id) {
        auto request = of(Type::Port, std::move(target));
        request.text = std::move(id);
        return request;
    }
    [[nodiscard]] static Request make_default(Target target) {
        return of(Type::MakeDefault, std::move(target));
    }
    [[nodiscard]] static Request move(Target target, std::string to) {
        auto request = of(Type::Move, std::move(target));
        request.text = std::move(to);
        return request;
    }

    [[nodiscard]] bool operator==(const Request&) const = default;

private:
    [[nodiscard]] static Request of(Type type, Target target) {
        Request request;
        request.type = type;
        request.target = std::move(target);
        return request;
    }
};

/// A request as text, for logs and for tests: `Volume(Sink("speakers"), 55.0)`,
/// `Move(Stream(5), "hdmi")`.
[[nodiscard]] std::string describe(const Request& request);

/// What the backend follows while connected.
struct Follow {
    bool devices = false;
    bool streams = false;

    [[nodiscard]] bool operator==(const Follow&) const = default;
};

/// Connects and follows what its `Follow` says; disconnects when it says nothing.
class Backend : public Source<Snapshot, Follow> {
public:
    /// Sends `request`, the write ending once the server has answered.
    [[nodiscard]] virtual Write send(Request request) = 0;
};

/// A backend for tests and `lunebar --test`: the test sets the snapshot and reads back what was
/// followed and sent. Requests are applied to the snapshot, as a server would confirm them.
class FakeBackend final : public FakeSource<Backend, Snapshot, Follow, Request> {
public:
    Write send(Request request) override;
};

} // namespace lunebar::services::audio
