#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/services/audio/snapshot.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/services/service.hpp"
#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <memory>
#include <span>
#include <string_view>

namespace lunebar::services::audio {

/// `svc.audio`: the audio backend's snapshot as fields, its levels, mutes and ports as writable
/// fields through a coalescing setter, and default devices and stream moves as methods. The
/// `devices` feed keeps the backend connected; `streams` adds the apps' streams. The audio server
/// has no bus name to watch, so `available` belongs to `devices` too.
class AudioService final : public Service {
public:
    static constexpr double kDefaultMaxVolume = 100.0;

    [[nodiscard]] static std::shared_ptr<AudioService> make(core::Scheduler& scheduler,
                                                            std::shared_ptr<Backend> backend);

    /// Swaps the backend: tests fake the server with it.
    void use_backend(std::shared_ptr<Backend> backend);

    [[nodiscard]] std::shared_ptr<Published> published() const override {
        return backed_->published();
    }
    [[nodiscard]] std::shared_ptr<Feeds> feeds() const override { return backed_->feeds(); }
    contract::Value call(std::string_view method, std::span<const contract::Value> args) override;
    void write(std::optional<std::string_view> list, const contract::Value& id,
               std::string_view field, const contract::Value& value) override;
    [[nodiscard]] std::expected<void, std::string>
    set_option(std::string_view name, const contract::Value& value) override;
    void reset_option(std::string_view name) override;

    /// Checks `services.audio.<name>` without a service.
    [[nodiscard]] static std::expected<void, std::string>
    check_option(std::string_view name, const contract::Value& value);

private:
    AudioService() = default;

    void send(const Request& request, std::string_view feed);

    std::shared_ptr<Backed<Snapshot, Follow>> backed_;
    std::shared_ptr<Backend> backend_;
    std::shared_ptr<Setter> setter_;
    /// Shared with the values function, which publishes it.
    std::shared_ptr<double> max_volume_ = std::make_shared<double>(kDefaultMaxVolume);
};

/// The registry's entry for the real service, over libpulse.
[[nodiscard]] ServiceSpec spec(core::Scheduler& scheduler);

} // namespace lunebar::services::audio
