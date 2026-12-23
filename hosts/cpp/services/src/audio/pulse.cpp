#include "lunebar/services/audio/pulse.hpp"

#include "lunebar/core/log.hpp"

namespace lunebar::services::audio {

std::shared_ptr<Pulse> Pulse::make(core::Scheduler& scheduler, Connect connect) {
    return std::shared_ptr<Pulse>(new Pulse(scheduler, std::move(connect)));
}

// At once: the services drop after the main loop has stopped, and no callback is running.
Pulse::~Pulse() = default;

void Pulse::follow(const Follow& follow) {
    const auto was = std::exchange(follow_, follow);
    if (!wanted()) {
        disconnect();
        return;
    }
    if (connection_ == nullptr) {
        connect();
        return;
    }
    if (ready_ && follow != was) {
        connection_->subscribe(follow.streams);
        if (follow.streams && !was.streams) {
            fetch_streams();
        }
    }
}

void Pulse::connect() {
    const auto generation = ++generation_;
    try {
        connection_ = connect_(events_for(generation));
    } catch (const core::Error& error) {
        log_loss(std::string("can't connect to the audio server: ") + error.what());
        retry_later();
    }
}

Pulse::Connection::Events Pulse::events_for(std::uint64_t generation) {
    const auto weak = weak_from_this();
    return {.state =
                [weak, generation](pulse::State state) {
                    if (const auto self = weak.lock()) {
                        self->state_changed(generation, state);
                    }
                },
            .event =
                [weak, generation](pulse::Facility facility, pulse::Operation operation,
                                   std::uint32_t index) {
                    if (const auto self = weak.lock()) {
                        self->event(generation, facility, operation, index);
                    }
                }};
}

void Pulse::disconnect() {
    retry_.reset();
    ready_ = false;
    gate_->mark_failed(core::Error::failed("lost the audio server"));
    gate_ = std::make_shared<core::ReadyGate>();
    fail_all("lost the audio server");
    // Freed later: this may run inside one of the connection's own callbacks.
    if (connection_) {
        scheduler_.post([old = std::move(connection_)] {});
    }
}

void Pulse::retry_later() {
    retry_ = core::ScopedTimer(scheduler_, scheduler_.after(kRetry, [weak = weak_from_this()] {
        if (const auto self = weak.lock(); self && self->connection_ == nullptr && self->wanted()) {
            self->connect();
        }
    }));
}

void Pulse::state_changed(std::uint64_t generation, pulse::State state) {
    if (!is_current(generation)) {
        return;
    }
    if (state == pulse::State::Ready) {
        became_ready();
    } else if (state == pulse::State::Failed || state == pulse::State::Terminated) {
        lost();
    }
}

void Pulse::became_ready() {
    core::log_info("audio", "connected to the audio server");
    loss_logged_ = false;
    ready_ = true;
    available_ = true;
    connection_->subscribe(follow_.streams);
    // Requests waiting for the connection go once these fetches end; an older connection's
    // unfinished fetches never will.
    loading_ = 0;
    fetch_all();
}

void Pulse::lost() {
    log_loss("lost the audio server; retrying");
    disconnect();
    available_ = false;
    tables_ = {};
    volumes_.clear();
    notifier_.notify();
    retry_later();
}

// Logged once until the server is back.
void Pulse::log_loss(const std::string& message) {
    if (!std::exchange(loss_logged_, true)) {
        core::log_warn("audio", "{}", message);
    }
}

} // namespace lunebar::services::audio
