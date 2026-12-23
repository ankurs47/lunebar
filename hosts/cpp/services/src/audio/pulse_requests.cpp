#include "lunebar/core/error.hpp"
#include "lunebar/services/audio/pulse.hpp"

#include <format>

namespace lunebar::services::audio {

namespace {

pulse::Item item_of(const Target& target) {
    switch (target.kind) {
    case Kind::Sink:
        return {.object = pulse::Object::Sink, .name = target.name, .index = 0};
    case Kind::Source:
        return {.object = pulse::Object::Source, .name = target.name, .index = 0};
    case Kind::Stream:
        return {.object = pulse::Object::SinkInput, .name = {}, .index = target.index};
    case Kind::Recording:
        return {.object = pulse::Object::SourceOutput, .name = {}, .index = target.index};
    }
    return {};
}

core::Error failed(const std::string& reason) {
    return core::Error::failed(reason);
}

} // namespace

Write Pulse::send(Request request) {
    return send_when_ready(weak_from_this(), &scheduler_, gate_, std::move(request));
}

// Waits at the gate (a request made before the connection is ready, for at most the timeout),
// then starts the request while the backend is still there, and waits for the answer without it.
Write Pulse::send_when_ready(std::weak_ptr<Pulse> weak, core::Scheduler* scheduler,
                             std::shared_ptr<core::ReadyGate> gate, Request request) {
    // Stopped on purpose: a write that waited behind a failed one has nowhere to go.
    if (const auto self = weak.lock(); self && !self->wanted()) {
        throw failed("the audio server isn't followed");
    }
    try {
        co_await gate->wait(*scheduler, kRequestTimeout, {});
    } catch (const core::Error& error) {
        throw failed(error.kind() == core::ErrorKind::TimedOut ? "the audio server isn't available"
                                                               : error.what());
    }
    core::Task<void> ended;
    {
        const auto self = weak.lock();
        if (!self) {
            throw failed("the audio backend is gone");
        }
        ended = self->run(request);
    }
    co_await std::move(ended);
}

// Starts `request` on the connection; the task it returns ends with the server's answer.
core::Task<void> Pulse::run(const Request& request) {
    const auto id = ++next_answer_;
    auto answered = track(id);
    const auto done = [weak = weak_from_this(), id](bool ok) {
        if (const auto self = weak.lock()) {
            self->answer(id, ok);
        }
    };
    if (connection_ == nullptr) {
        answered->mark_failed(failed("not connected"));
    } else if (!dispatch(request, done)) {
        answered->mark_failed(failed("the audio server can't apply that"));
    }
    return wait_answer(weak_from_this(), &scheduler_, std::move(answered), id);
}

// Sends the request through the connection; false when it names nothing that can be changed, or
// a level for an item whose channels aren't known.
bool Pulse::dispatch(const Request& request, Connection::Done done) {
    const auto item = item_of(request.target);
    switch (request.type) {
    case Request::Type::Volume: {
        const auto volumes = volumes_.find(request.target);
        return volumes != volumes_.end() &&
               connection_->set_volume(item, scaled(volumes->second, request.volume),
                                       std::move(done));
    }
    case Request::Type::Mute:
        return connection_->set_mute(item, request.muted, std::move(done));
    case Request::Type::Port:
        return connection_->set_port(item, request.text, std::move(done));
    case Request::Type::MakeDefault:
        return connection_->make_default(item.object, request.target.name, std::move(done));
    case Request::Type::Move:
        return connection_->move(item, request.text, std::move(done));
    }
    return false;
}

std::shared_ptr<core::ReadyGate> Pulse::track(std::uint64_t id) {
    return answers_.emplace(id, std::make_shared<core::ReadyGate>()).first->second;
}

// Called outside the map: the receiver may send the next request.
void Pulse::answer(std::uint64_t id, bool ok) {
    const auto found = answers_.find(id);
    if (found == answers_.end()) {
        return;
    }
    const auto answered = std::move(found->second);
    answers_.erase(found);
    if (ok) {
        answered->mark_ready();
    } else {
        answered->mark_failed(failed("the audio server refused it"));
    }
}

void Pulse::fail_all(const std::string& reason) {
    const auto pending = std::exchange(answers_, {});
    for (const auto& [id, answered] : pending) {
        answered->mark_failed(failed(reason));
    }
}

core::Task<void> Pulse::wait_answer(std::weak_ptr<Pulse> weak, core::Scheduler* scheduler,
                                    std::shared_ptr<core::ReadyGate> answered, std::uint64_t id) {
    std::optional<core::Error> failure;
    try {
        co_await answered->wait(*scheduler, kRequestTimeout, {});
    } catch (const core::Error& error) {
        failure = error.kind() == core::ErrorKind::TimedOut
                      ? failed("the audio server didn't answer")
                      : error;
    }
    // Gone, or answered: either way nothing is left to track.
    if (const auto self = weak.lock()) {
        self->answers_.erase(id);
    }
    if (failure) {
        throw *failure;
    }
}

} // namespace lunebar::services::audio
