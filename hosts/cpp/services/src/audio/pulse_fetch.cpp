#include "lunebar/services/audio/pulse.hpp"

#include <algorithm>
#include <ranges>

namespace lunebar::services::audio {

namespace {

template <typename... Handlers> struct Overloaded : Handlers... {
    using Handlers::operator()...;
};

} // namespace

Pulse::Entry Pulse::sink_entry(const pulse::Device& sink) {
    return SinkEntry{convert(sink)};
}

Pulse::Entry Pulse::source_entry(const pulse::Device& source) {
    if (source.monitor_of_sink) {
        return MonitorEntry{};
    }
    return SourceEntry{convert(source)};
}

Pulse::Entry Pulse::stream_entry(const pulse::Stream& stream) {
    return StreamEntry{convert(stream), stream.device};
}

Pulse::Entry Pulse::recording_entry(const pulse::Stream& stream) {
    return RecordingEntry{convert(stream), stream.device};
}

void Pulse::fetch_all() {
    fetch_server();
    fetch_devices();
    if (follow_.streams) {
        fetch_streams();
    }
}

void Pulse::fetch_server() {
    connection_->server([weak = weak_from_this(), generation = generation_](pulse::Server server) {
        const auto self = weak.lock();
        if (!self || !self->is_current(generation)) {
            return;
        }
        self->tables_.default_sink = std::move(server.default_sink);
        self->tables_.default_source = std::move(server.default_source);
        self->notifier_.notify();
    });
}

// A list fetch's items are kept until the list ends, then they replace the facility's table.
template <typename Info, typename Make>
Pulse::Connection::Listing<Info> Pulse::batch_listing(pulse::Facility facility, Make make) {
    const auto batch = start_batch(facility);
    return {.item = [batch, make](
                        const Info& info) { batch->entries.emplace_back(info.index, make(info)); },
            .end =
                [batch] {
                    if (const auto self = batch->pulse.lock()) {
                        self->end_batch(batch);
                    }
                }};
}

// One item an event names: stored as soon as it arrives.
template <typename Info, typename Make>
Pulse::Connection::Listing<Info> Pulse::one_listing(std::uint32_t index, Make make) {
    return {.item =
                [weak = weak_from_this(), generation = generation_, index, make](const Info& info) {
                    const auto self = weak.lock();
                    if (self && self->is_current(generation)) {
                        self->put(index, make(info));
                        self->notifier_.notify();
                    }
                },
            .end = [] {}};
}

std::shared_ptr<Pulse::Batch> Pulse::start_batch(pulse::Facility facility) {
    ++loading_;
    auto batch = std::make_shared<Batch>();
    batch->pulse = weak_from_this();
    batch->generation = generation_;
    batch->facility = facility;
    return batch;
}

void Pulse::end_batch(const std::shared_ptr<Batch>& batch) {
    if (!is_current(batch->generation)) {
        return;
    }
    replace(batch->facility, std::move(batch->entries));
    loaded();
}

void Pulse::fetch_devices() {
    connection_->sinks(batch_listing<pulse::Device>(pulse::Facility::Sink, sink_entry));
    connection_->sources(batch_listing<pulse::Device>(pulse::Facility::Source, source_entry));
}

void Pulse::fetch_streams() {
    connection_->sink_inputs(
        batch_listing<pulse::Stream>(pulse::Facility::SinkInput, stream_entry));
    connection_->source_outputs(
        batch_listing<pulse::Stream>(pulse::Facility::SourceOutput, recording_entry));
}

void Pulse::event(std::uint64_t generation, pulse::Facility facility, pulse::Operation operation,
                  std::uint32_t index) {
    if (!is_current(generation)) {
        return;
    }
    if (facility == pulse::Facility::Server) {
        fetch_server();
    } else if (operation == pulse::Operation::Removed) {
        remove(facility, index);
        notifier_.notify();
    } else {
        fetch_one(facility, index);
    }
}

void Pulse::fetch_one(pulse::Facility facility, std::uint32_t index) {
    using pulse::Facility;
    using pulse::Object;
    switch (facility) {
    case Facility::Sink:
        connection_->device(Object::Sink, index, one_listing<pulse::Device>(index, sink_entry));
        break;
    case Facility::Source:
        connection_->device(Object::Source, index, one_listing<pulse::Device>(index, source_entry));
        break;
    case Facility::SinkInput:
        connection_->stream(Object::SinkInput, index,
                            one_listing<pulse::Stream>(index, stream_entry));
        break;
    case Facility::SourceOutput:
        connection_->stream(Object::SourceOutput, index,
                            one_listing<pulse::Stream>(index, recording_entry));
        break;
    default:
        break;
    }
}

// Replaces the facility's table with what a list fetch found.
void Pulse::replace(pulse::Facility facility, Entries entries) {
    std::vector<std::uint32_t> indexes;
    switch (facility) {
    case pulse::Facility::Sink:
        std::ranges::copy(tables_.sinks | std::views::keys, std::back_inserter(indexes));
        break;
    case pulse::Facility::Source:
        std::ranges::copy(tables_.sources | std::views::keys, std::back_inserter(indexes));
        std::ranges::copy(tables_.monitors, std::back_inserter(indexes));
        break;
    case pulse::Facility::SinkInput:
        std::ranges::copy(tables_.streams | std::views::keys, std::back_inserter(indexes));
        break;
    case pulse::Facility::SourceOutput:
        std::ranges::copy(tables_.recordings | std::views::keys, std::back_inserter(indexes));
        break;
    default:
        break;
    }
    for (const auto index : indexes) {
        remove(facility, index);
    }
    for (auto& [index, entry] : entries) {
        put(index, std::move(entry));
    }
    notifier_.notify();
}

void Pulse::put(std::uint32_t index, Entry entry) {
    std::visit(
        Overloaded{[&](SinkEntry& sink) {
                       volumes_[Target::sink(sink.device.item.id)] = std::move(sink.device.volumes);
                       tables_.sinks[index] = std::move(sink.device.item);
                   },
                   [&](SourceEntry& source) {
                       volumes_[Target::source(source.device.item.id)] =
                           std::move(source.device.volumes);
                       tables_.monitors.erase(index);
                       tables_.sources[index] = std::move(source.device.item);
                   },
                   [&](MonitorEntry&) { tables_.monitors.insert(index); },
                   [&](StreamEntry& stream) {
                       volumes_[Target::stream(index)] = std::move(stream.stream.volumes);
                       tables_.streams[index] = {std::move(stream.stream.item), stream.at};
                   },
                   [&](RecordingEntry& recording) {
                       volumes_[Target::recording(index)] = std::move(recording.stream.volumes);
                       tables_.recordings[index] = {std::move(recording.stream.item), recording.at};
                   }},
        entry);
}

// Takes the item out of its table, with the channel volumes kept for it.
void Pulse::remove(pulse::Facility facility, std::uint32_t index) {
    std::optional<Target> target;
    const auto take = [&](auto& table, auto make) {
        if (const auto found = table.find(index); found != table.end()) {
            target = make(found->second);
            table.erase(found);
        }
    };
    switch (facility) {
    case pulse::Facility::Sink:
        take(tables_.sinks, [](const Device& sink) { return Target::sink(sink.id); });
        break;
    case pulse::Facility::Source:
        tables_.monitors.erase(index);
        take(tables_.sources, [](const Device& source) { return Target::source(source.id); });
        break;
    case pulse::Facility::SinkInput:
        take(tables_.streams, [index](const Placed&) { return Target::stream(index); });
        break;
    case pulse::Facility::SourceOutput:
        take(tables_.recordings, [index](const Placed&) { return Target::recording(index); });
        break;
    default:
        break;
    }
    if (target) {
        volumes_.erase(*target);
    }
}

// A list fetch ended: once none is left, the requests that waited go.
void Pulse::loaded() {
    loading_ = loading_ > 0 ? loading_ - 1 : 0;
    if (loading_ == 0 && ready_) {
        gate_->mark_ready();
    }
}

} // namespace lunebar::services::audio
