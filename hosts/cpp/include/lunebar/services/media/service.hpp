#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/services/feeds.hpp"
#include "lunebar/services/media/snapshot.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/services/service.hpp"
#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::services::media {

/// `svc.media`: the MPRIS players as a list, the current one, and its position. The `players`
/// feed keeps the backend connected and is held for good: which player is current depends on what
/// started playing since, which only a connection that stays up can see. The `position` feed makes
/// the backend read positions; the service counts on from them, ticking on each whole second of
/// the track while the current player plays. Controls are methods on the service (the current
/// player) and on each player; volume, shuffle and repeat are writable fields of a player through
/// a coalescing setter, and `position` of the service seeks.
class MediaService final : public Service {
public:
    [[nodiscard]] static std::shared_ptr<MediaService> make(core::Scheduler& scheduler,
                                                            std::shared_ptr<Backend> backend);

    /// Swaps the backend: tests fake the players with it.
    void use_backend(std::shared_ptr<Backend> backend);

    [[nodiscard]] std::shared_ptr<Published> published() const override {
        return backed_->published();
    }
    [[nodiscard]] std::shared_ptr<Feeds> feeds() const override { return backed_->feeds(); }

    contract::Value call(std::string_view method, std::span<const contract::Value> args) override;
    void write(std::optional<std::string_view> list, const contract::Value& id,
               std::string_view field, const contract::Value& value) override;

    /// When the next republish is due, if one is: at the next whole second of the track while the
    /// position is read and the current player plays.
    [[nodiscard]] std::optional<std::chrono::milliseconds> next_tick() const;

private:
    explicit MediaService(core::Scheduler& scheduler) : scheduler_(scheduler) {}

    void schedule_tick();
    void send(Request request, std::string_view feed);

    core::Scheduler& scheduler_;
    std::shared_ptr<Backed<Snapshot, Follow>> backed_;
    std::shared_ptr<Backend> backend_;
    std::shared_ptr<Setter> setter_;
    core::ScopedTimer ticker_;
    /// The `players` feed, held for good.
    std::optional<Lease> always_on_;
};

/// The registry's entry for the real service, over the session bus.
[[nodiscard]] ServiceSpec spec(core::Scheduler& scheduler);

} // namespace lunebar::services::media
