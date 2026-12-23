#pragma once

#include "lunebar/platform/pulse/types.hpp"

#include <functional>
#include <memory>
#include <string>

namespace lunebar::platform::pulse {

/// One connection to the audio server (PulseAudio, or PipeWire's pulse server) on the default
/// GLib main context. It waits for a server that is not up yet but never starts one: a bar must
/// not spawn daemons. libpulse may call back while it is busy, so a connection that is dropped
/// from inside one of its own callbacks must not be freed there; and the callbacks of a closed
/// connection never run.
class Connection {
public:
    /// What the server tells, on the main context.
    struct Events {
        std::function<void(State)> state;
        std::function<void(Facility, Operation, std::uint32_t index)> event;
    };

    /// A list query's items, then its end (also for a failed one, and from inside the query call
    /// itself when libpulse refuses to start it).
    template <typename T> struct Listing {
        std::function<void(T)> item;
        std::function<void()> end;
    };

    /// How a change ended: whether the server accepted it.
    using Done = std::function<void(bool ok)>;

    /// Starts connecting. Throws `core::Error` when libpulse cannot even begin.
    [[nodiscard]] static std::unique_ptr<Connection> open(Events events);

    virtual ~Connection() = default;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&&) = delete;
    Connection& operator=(Connection&&) = delete;

    /// Follows the server's defaults and devices, and the apps' streams when `streams`.
    virtual void subscribe(bool streams) = 0;

    virtual void server(std::function<void(Server)> reply) = 0;
    virtual void sinks(Listing<Device> listing) = 0;
    virtual void sources(Listing<Device> listing) = 0;
    virtual void sink_inputs(Listing<Stream> listing) = 0;
    virtual void source_outputs(Listing<Stream> listing) = 0;
    /// One item by its index: the sink, source, sink input or source output `index` names.
    virtual void device(Object object, std::uint32_t index, Listing<Device> listing) = 0;
    virtual void stream(Object object, std::uint32_t index, Listing<Stream> listing) = 0;

    /// Each change returns false when it names nothing libpulse can change; `done` is then not
    /// called.
    [[nodiscard]] virtual bool set_volume(const Item& item, const Volumes& volume, Done done) = 0;
    [[nodiscard]] virtual bool set_mute(const Item& item, bool mute, Done done) = 0;
    [[nodiscard]] virtual bool set_port(const Item& item, const std::string& port, Done done) = 0;
    /// Moves a stream to the sink or source called `to`.
    [[nodiscard]] virtual bool move(const Item& item, const std::string& to, Done done) = 0;
    /// Makes the sink or source `name` the default.
    [[nodiscard]] virtual bool make_default(Object object, const std::string& name, Done done) = 0;

protected:
    Connection() = default;
};

} // namespace lunebar::platform::pulse
