#include "lunebar/platform/pulse/connection.hpp"

#include "lunebar/core/error.hpp"

#include "convert.hpp"

#include <algorithm>
#include <pulse/context.h>
#include <pulse/error.h>
#include <pulse/glib-mainloop.h>
#include <pulse/introspect.h>
#include <pulse/proplist.h>
#include <pulse/subscribe.h>
#include <utility>
#include <vector>

namespace lunebar::platform::pulse {

namespace {

Device value_of(const pa_sink_info& info) {
    return device_of(info);
}
Device value_of(const pa_source_info& info) {
    return device_of(info);
}
Stream value_of(const pa_sink_input_info& info) {
    return stream_of(info);
}
Stream value_of(const pa_source_output_info& info) {
    return stream_of(info);
}

Facility facility_of(unsigned type) {
    switch (type & PA_SUBSCRIPTION_EVENT_FACILITY_MASK) {
    case PA_SUBSCRIPTION_EVENT_SERVER:
        return Facility::Server;
    case PA_SUBSCRIPTION_EVENT_SINK:
        return Facility::Sink;
    case PA_SUBSCRIPTION_EVENT_SOURCE:
        return Facility::Source;
    case PA_SUBSCRIPTION_EVENT_SINK_INPUT:
        return Facility::SinkInput;
    case PA_SUBSCRIPTION_EVENT_SOURCE_OUTPUT:
        return Facility::SourceOutput;
    default:
        return Facility::Other;
    }
}

Operation operation_of(unsigned type) {
    switch (type & PA_SUBSCRIPTION_EVENT_TYPE_MASK) {
    case PA_SUBSCRIPTION_EVENT_REMOVE:
        return Operation::Removed;
    case PA_SUBSCRIPTION_EVENT_NEW:
        return Operation::New;
    default:
        return Operation::Changed;
    }
}

State state_of(pa_context_state_t state) {
    switch (state) {
    case PA_CONTEXT_READY:
        return State::Ready;
    case PA_CONTEXT_FAILED:
        return State::Failed;
    case PA_CONTEXT_TERMINATED:
        return State::Terminated;
    default:
        return State::Connecting;
    }
}

class PulseConnection final : public Connection {
public:
    explicit PulseConnection(Events events) : events_(std::move(events)) {}
    ~PulseConnection() override { close(); }

    void begin();

    void subscribe(bool streams) override;
    void server(std::function<void(Server)> reply) override;
    void sinks(Listing<Device> listing) override;
    void sources(Listing<Device> listing) override;
    void sink_inputs(Listing<Stream> listing) override;
    void source_outputs(Listing<Stream> listing) override;
    void device(Object object, std::uint32_t index, Listing<Device> listing) override;
    void stream(Object object, std::uint32_t index, Listing<Stream> listing) override;
    bool set_volume(const Item& item, const Volumes& volume, Done done) override;
    bool set_mute(const Item& item, bool mute, Done done) override;
    bool set_port(const Item& item, const std::string& port, Done done) override;
    bool move(const Item& item, const std::string& to, Done done) override;
    bool make_default(Object object, const std::string& name, Done done) override;

private:
    /// A query or change in flight: libpulse holds a pointer to it until it ends.
    struct Call {
        PulseConnection* owner = nullptr;
        pa_operation* operation = nullptr;
        /// A list's items (`info` set) and its end (`ended`).
        std::function<void(const void* info, bool ended)> list;
        std::function<void(const pa_server_info&)> server;
        Done done;
    };

    static void state_callback(pa_context* /*context*/, void* data) {
        static_cast<PulseConnection*>(data)->state_changed();
    }
    static void event_callback(pa_context* /*context*/, pa_subscription_event_type_t type,
                               std::uint32_t index, void* data) {
        static_cast<PulseConnection*>(data)->event(type, index);
    }
    template <typename Info>
    static void list_callback(pa_context* /*context*/, const Info* info, int end, void* data) {
        auto* const call = static_cast<Call*>(data);
        if (end == 0) {
            call->list(info, false);
            return;
        }
        // Ended, or failed: the call is over, and freed after its last handler.
        if (const auto owned = call->owner->take(call)) {
            owned->list(nullptr, true);
        }
    }
    static void server_callback(pa_context* /*context*/, const pa_server_info* info, void* data) {
        auto* const call = static_cast<Call*>(data);
        const auto owned = call->owner->take(call);
        if (owned && info != nullptr) {
            owned->server(*info);
        }
    }
    static void success_callback(pa_context* /*context*/, int success, void* data) {
        auto* const call = static_cast<Call*>(data);
        if (const auto owned = call->owner->take(call)) {
            owned->done(success != 0);
        }
    }

    void close();
    void state_changed();
    void event(unsigned type, std::uint32_t index);
    Call* start_call();
    std::unique_ptr<Call> take(Call* call);
    /// Tracks `operation` for `call`; false (and the call dropped) when libpulse refused.
    bool track(Call* call, pa_operation* operation);

    /// A query for items: `query(context, callback, call)` starts it.
    template <typename Info, typename Value, typename Query>
    void query(Listing<Value> listing, Query start);
    /// A change: `send(call)` starts it, answering through `success_callback`.
    template <typename Send> bool change(Done done, Send send);

    Events events_;
    pa_glib_mainloop* mainloop_ = nullptr;
    pa_context* context_ = nullptr;
    std::vector<std::unique_ptr<Call>> calls_;
};

void PulseConnection::begin() {
    mainloop_ = pa_glib_mainloop_new(nullptr);
    if (mainloop_ == nullptr) {
        throw core::Error::failed("no main loop for the audio server");
    }
    pa_proplist* const props = pa_proplist_new();
    pa_proplist_sets(props, PA_PROP_APPLICATION_NAME, "Lunebar");
    pa_proplist_sets(props, PA_PROP_APPLICATION_ID, "dev.lunebar.Lunebar");
    context_ = pa_context_new_with_proplist(pa_glib_mainloop_get_api(mainloop_), "Lunebar", props);
    pa_proplist_free(props);
    if (context_ == nullptr) {
        close();
        throw core::Error::failed("no context for the audio server");
    }
    pa_context_set_state_callback(context_, state_callback, this);
    pa_context_set_subscribe_callback(context_, event_callback, this);
    // Wait for a server to appear, but never start one.
    const auto flags = static_cast<pa_context_flags_t>(PA_CONTEXT_NOFAIL | PA_CONTEXT_NOAUTOSPAWN);
    if (pa_context_connect(context_, nullptr, flags, nullptr) < 0) {
        const std::string reason = pa_strerror(pa_context_errno(context_));
        close();
        throw core::Error::failed("can't connect to the audio server: " + reason);
    }
}

// The context goes before the main loop it runs on.
void PulseConnection::close() {
    events_ = {};
    for (const auto& call : calls_) {
        if (call->operation != nullptr) {
            pa_operation_cancel(call->operation);
            pa_operation_unref(call->operation);
        }
    }
    calls_.clear();
    if (context_ != nullptr) {
        pa_context_set_state_callback(context_, nullptr, nullptr);
        pa_context_set_subscribe_callback(context_, nullptr, nullptr);
        pa_context_disconnect(context_);
        pa_context_unref(context_);
        context_ = nullptr;
    }
    if (mainloop_ != nullptr) {
        pa_glib_mainloop_free(mainloop_);
        mainloop_ = nullptr;
    }
}

void PulseConnection::state_changed() {
    if (events_.state) {
        events_.state(state_of(pa_context_get_state(context_)));
    }
}

void PulseConnection::event(unsigned type, std::uint32_t index) {
    if (events_.event) {
        events_.event(facility_of(type), operation_of(type), index);
    }
}

PulseConnection::Call* PulseConnection::start_call() {
    calls_.push_back(std::make_unique<Call>());
    calls_.back()->owner = this;
    return calls_.back().get();
}

std::unique_ptr<PulseConnection::Call> PulseConnection::take(Call* call) {
    const auto found =
        std::ranges::find_if(calls_, [call](const auto& each) { return each.get() == call; });
    if (found == calls_.end()) {
        return nullptr;
    }
    auto owned = std::move(*found);
    calls_.erase(found);
    if (owned->operation != nullptr) {
        pa_operation_unref(owned->operation);
        owned->operation = nullptr;
    }
    return owned;
}

bool PulseConnection::track(Call* call, pa_operation* operation) {
    if (operation == nullptr) {
        std::erase_if(calls_, [call](const auto& each) { return each.get() == call; });
        return false;
    }
    call->operation = operation;
    return true;
}

void PulseConnection::subscribe(bool streams) {
    auto mask = static_cast<unsigned>(PA_SUBSCRIPTION_MASK_SERVER | PA_SUBSCRIPTION_MASK_SINK |
                                      PA_SUBSCRIPTION_MASK_SOURCE);
    if (streams) {
        mask |= static_cast<unsigned>(PA_SUBSCRIPTION_MASK_SINK_INPUT |
                                      PA_SUBSCRIPTION_MASK_SOURCE_OUTPUT);
    }
    if (auto* const operation = pa_context_subscribe(
            context_, static_cast<pa_subscription_mask_t>(mask), nullptr, nullptr)) {
        pa_operation_unref(operation);
    }
}

void PulseConnection::server(std::function<void(Server)> reply) {
    auto* const call = start_call();
    call->server = [reply = std::move(reply)](const pa_server_info& info) {
        reply(server_of(info));
    };
    (void)track(call, pa_context_get_server_info(context_, server_callback, call));
}

template <typename Info, typename Value, typename Query>
void PulseConnection::query(Listing<Value> listing, Query start) {
    auto* const call = start_call();
    auto end = listing.end;
    call->list = [listing = std::move(listing)](const void* info, bool ended) {
        if (ended) {
            listing.end();
        } else {
            listing.item(value_of(*static_cast<const Info*>(info)));
        }
    };
    if (!track(call, start(context_, &list_callback<Info>, call))) {
        end(); // libpulse refused: the listing ends at once, empty
    }
}

void PulseConnection::sinks(Listing<Device> listing) {
    query<pa_sink_info, Device>(std::move(listing), pa_context_get_sink_info_list);
}

void PulseConnection::sources(Listing<Device> listing) {
    query<pa_source_info, Device>(std::move(listing), pa_context_get_source_info_list);
}

void PulseConnection::sink_inputs(Listing<Stream> listing) {
    query<pa_sink_input_info, Stream>(std::move(listing), pa_context_get_sink_input_info_list);
}

void PulseConnection::source_outputs(Listing<Stream> listing) {
    query<pa_source_output_info, Stream>(std::move(listing),
                                         pa_context_get_source_output_info_list);
}

void PulseConnection::device(Object object, std::uint32_t index, Listing<Device> listing) {
    if (object == Object::Sink) {
        query<pa_sink_info, Device>(
            std::move(listing), [index](pa_context* context, auto callback, void* data) {
                return pa_context_get_sink_info_by_index(context, index, callback, data);
            });
    } else if (object == Object::Source) {
        query<pa_source_info, Device>(
            std::move(listing), [index](pa_context* context, auto callback, void* data) {
                return pa_context_get_source_info_by_index(context, index, callback, data);
            });
    }
}

void PulseConnection::stream(Object object, std::uint32_t index, Listing<Stream> listing) {
    if (object == Object::SinkInput) {
        query<pa_sink_input_info, Stream>(
            std::move(listing), [index](pa_context* context, auto callback, void* data) {
                return pa_context_get_sink_input_info(context, index, callback, data);
            });
    } else if (object == Object::SourceOutput) {
        query<pa_source_output_info, Stream>(
            std::move(listing), [index](pa_context* context, auto callback, void* data) {
                return pa_context_get_source_output_info(context, index, callback, data);
            });
    }
}

template <typename Send> bool PulseConnection::change(Done done, Send send) {
    auto* const call = start_call();
    call->done = std::move(done);
    return track(call, send(call));
}

bool PulseConnection::set_volume(const Item& item, const Volumes& volume, Done done) {
    const auto cvolume = cvolume_of(volume);
    if (pa_cvolume_valid(&cvolume) == 0) {
        return false;
    }
    const auto* const name = item.name.c_str();
    return change(std::move(done), [&](Call* call) {
        switch (item.object) {
        case Object::Sink:
            return pa_context_set_sink_volume_by_name(context_, name, &cvolume, success_callback,
                                                      call);
        case Object::Source:
            return pa_context_set_source_volume_by_name(context_, name, &cvolume, success_callback,
                                                        call);
        case Object::SinkInput:
            return pa_context_set_sink_input_volume(context_, item.index, &cvolume,
                                                    success_callback, call);
        case Object::SourceOutput:
            return pa_context_set_source_output_volume(context_, item.index, &cvolume,
                                                       success_callback, call);
        }
        return static_cast<pa_operation*>(nullptr);
    });
}

bool PulseConnection::set_mute(const Item& item, bool mute, Done done) {
    const int on = mute ? 1 : 0;
    const auto* const name = item.name.c_str();
    return change(std::move(done), [&](Call* call) {
        switch (item.object) {
        case Object::Sink:
            return pa_context_set_sink_mute_by_name(context_, name, on, success_callback, call);
        case Object::Source:
            return pa_context_set_source_mute_by_name(context_, name, on, success_callback, call);
        case Object::SinkInput:
            return pa_context_set_sink_input_mute(context_, item.index, on, success_callback, call);
        case Object::SourceOutput:
            return pa_context_set_source_output_mute(context_, item.index, on, success_callback,
                                                     call);
        }
        return static_cast<pa_operation*>(nullptr);
    });
}

bool PulseConnection::set_port(const Item& item, const std::string& port, Done done) {
    if (item.object != Object::Sink && item.object != Object::Source) {
        return false;
    }
    return change(std::move(done), [&](Call* call) {
        return item.object == Object::Sink
                   ? pa_context_set_sink_port_by_name(context_, item.name.c_str(), port.c_str(),
                                                      success_callback, call)
                   : pa_context_set_source_port_by_name(context_, item.name.c_str(), port.c_str(),
                                                        success_callback, call);
    });
}

bool PulseConnection::move(const Item& item, const std::string& to, Done done) {
    if (item.object != Object::SinkInput && item.object != Object::SourceOutput) {
        return false;
    }
    return change(std::move(done), [&](Call* call) {
        return item.object == Object::SinkInput
                   ? pa_context_move_sink_input_by_name(context_, item.index, to.c_str(),
                                                        success_callback, call)
                   : pa_context_move_source_output_by_name(context_, item.index, to.c_str(),
                                                           success_callback, call);
    });
}

bool PulseConnection::make_default(Object object, const std::string& name, Done done) {
    if (object != Object::Sink && object != Object::Source) {
        return false;
    }
    return change(std::move(done), [&](Call* call) {
        return object == Object::Sink
                   ? pa_context_set_default_sink(context_, name.c_str(), success_callback, call)
                   : pa_context_set_default_source(context_, name.c_str(), success_callback, call);
    });
}

} // namespace

std::unique_ptr<Connection> Connection::open(Events events) {
    auto connection = std::make_unique<PulseConnection>(std::move(events));
    connection->begin();
    return connection;
}

} // namespace lunebar::platform::pulse
