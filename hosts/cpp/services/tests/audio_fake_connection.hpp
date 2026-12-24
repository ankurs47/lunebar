#pragma once

#include "lunebar/platform/pulse/connection.hpp"

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lunebar::testing {

/// What a test scripts and reads back about one fake audio-server connection. Queries are answered
/// when the test flushes, as the real server answers later than the call.
struct PulseScript {
    platform::pulse::Connection::Events events;
    platform::pulse::Server server;
    std::vector<platform::pulse::Device> sinks;
    std::vector<platform::pulse::Device> sources;
    std::vector<platform::pulse::Stream> sink_inputs;
    std::vector<platform::pulse::Stream> source_outputs;

    struct Change {
        std::string what;
        platform::pulse::Connection::Done done;
    };

    std::deque<std::function<void()>> queue;
    std::vector<std::string> log;
    std::vector<Change> changes;
    bool refuse_changes = false;
    bool subscribed_streams = false;
    bool closed = false;

    /// Delivers every answer that is waiting, and those they bring.
    void flush() {
        while (!queue.empty()) {
            auto next = std::move(queue.front());
            queue.pop_front();
            next();
        }
    }
};

class FakePulseConnection final : public platform::pulse::Connection {
public:
    explicit FakePulseConnection(std::shared_ptr<PulseScript> script)
        : script_(std::move(script)) {}
    ~FakePulseConnection() override { script_->closed = true; }

    void subscribe(bool streams) override {
        script_->log.emplace_back(streams ? "subscribe streams" : "subscribe");
        script_->subscribed_streams = streams;
    }
    void server(std::function<void(platform::pulse::Server)> reply) override {
        script_->log.emplace_back("server");
        script_->queue.emplace_back(
            [script = script_, reply = std::move(reply)] { reply(script->server); });
    }
    void sinks(Listing<platform::pulse::Device> listing) override {
        list("sinks", script_->sinks, std::move(listing));
    }
    void sources(Listing<platform::pulse::Device> listing) override {
        list("sources", script_->sources, std::move(listing));
    }
    void sink_inputs(Listing<platform::pulse::Stream> listing) override {
        list("sink inputs", script_->sink_inputs, std::move(listing));
    }
    void source_outputs(Listing<platform::pulse::Stream> listing) override {
        list("source outputs", script_->source_outputs, std::move(listing));
    }
    void device(platform::pulse::Object object, std::uint32_t index,
                Listing<platform::pulse::Device> listing) override {
        const auto& all =
            object == platform::pulse::Object::Sink ? script_->sinks : script_->sources;
        one(object == platform::pulse::Object::Sink ? "sink" : "source", index, all,
            std::move(listing));
    }
    void stream(platform::pulse::Object object, std::uint32_t index,
                Listing<platform::pulse::Stream> listing) override {
        const auto& all = object == platform::pulse::Object::SinkInput ? script_->sink_inputs
                                                                       : script_->source_outputs;
        one(object == platform::pulse::Object::SinkInput ? "sink input" : "source output", index,
            all, std::move(listing));
    }

    bool set_volume(const platform::pulse::Item& item, const platform::pulse::Volumes& volume,
                    Done done) override {
        std::string text = "set_volume " + name(item) + " [";
        for (const auto each : volume) {
            text += std::to_string(each) + " ";
        }
        return change(text + "]", std::move(done));
    }
    bool set_mute(const platform::pulse::Item& item, bool mute, Done done) override {
        return change("set_mute " + name(item) + (mute ? " on" : " off"), std::move(done));
    }
    bool set_port(const platform::pulse::Item& item, const std::string& port, Done done) override {
        return change("set_port " + name(item) + " " + port, std::move(done));
    }
    bool move(const platform::pulse::Item& item, const std::string& to, Done done) override {
        return change("move " + name(item) + " " + to, std::move(done));
    }
    bool make_default(platform::pulse::Object object, const std::string& name_of,
                      Done done) override {
        const auto kind = object == platform::pulse::Object::Sink ? "sink" : "source";
        return change(std::string("make_default ") + kind + " " + name_of, std::move(done));
    }

private:
    static std::string name(const platform::pulse::Item& item) {
        using platform::pulse::Object;
        switch (item.object) {
        case Object::Sink:
            return "sink " + item.name;
        case Object::Source:
            return "source " + item.name;
        case Object::SinkInput:
            return "sink input " + std::to_string(item.index);
        case Object::SourceOutput:
            return "source output " + std::to_string(item.index);
        }
        return {};
    }

    bool change(const std::string& what, Done done) {
        script_->log.push_back(what);
        if (script_->refuse_changes) {
            return false;
        }
        script_->changes.push_back({what, std::move(done)});
        return true;
    }

    template <typename T>
    void list(const char* what, const std::vector<T>& items, Listing<T> listing) {
        script_->log.emplace_back(what);
        script_->queue.emplace_back([items, listing = std::move(listing)] {
            for (const auto& item : items) {
                listing.item(item);
            }
            listing.end();
        });
    }

    template <typename T>
    void one(const char* what, std::uint32_t index, const std::vector<T>& items,
             Listing<T> listing) {
        script_->log.push_back(std::string("get ") + what + " " + std::to_string(index));
        script_->queue.emplace_back([items, index, listing = std::move(listing)] {
            for (const auto& item : items) {
                if (item.index == index) {
                    listing.item(item);
                }
            }
            listing.end();
        });
    }

    std::shared_ptr<PulseScript> script_;
};

} // namespace lunebar::testing
