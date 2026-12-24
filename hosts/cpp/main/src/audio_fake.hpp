#pragma once

#include "lunebar/services/audio/snapshot.hpp"
#include "lunebar/services/registry.hpp"

#include "service_fakes.hpp"

#include <memory>
#include <string>

namespace lunebar::app {

/// An audio snapshot from a test's plain object: `{ available, default_sink, default_source,
/// sinks, sources, streams, recordings }`, items with the service's field names.
[[nodiscard]] services::audio::Snapshot audio_snapshot_of(const contract::Value& value);

/// The fake of `svc.audio`: its first snapshot replaces the real backend. Its requests are read
/// as text (`describe`); it follows `{ devices, streams }`.
class AudioFake final : public ServiceFake {
public:
    explicit AudioFake(services::Registry& registry) : registry_(registry) {}

    void set(const contract::Value& snapshot) override;
    bool set_on_follow(const contract::Value& snapshot) override;
    contract::Value take_requests() override;
    contract::Value following() override;

private:
    services::Registry& registry_;
    std::shared_ptr<services::audio::FakeBackend> fake_ =
        std::make_shared<services::audio::FakeBackend>();
    bool installed_ = false;
};

} // namespace lunebar::app
