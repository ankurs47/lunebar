#pragma once

#include "lunebar/services/compositor/compositor.hpp"
#include "lunebar/services/service.hpp"

#include <functional>
#include <memory>

namespace lunebar::services::compositor {

/// `svc.compositor`: the compositor's lists as service fields, republished whenever the backend
/// sends a snapshot, and its commands as methods. Always on: it has no feeds.
class CompositorService final : public Service {
public:
    [[nodiscard]] static std::shared_ptr<CompositorService>
    make(std::shared_ptr<Compositor> compositor);

    /// Calls `on_change` after each snapshot, in place of the previous follower: the app, which
    /// hides bars on fullscreen, told after the runtimes.
    void follow(std::function<void()> on_change) { follower_ = std::move(on_change); }
    [[nodiscard]] Compositor& compositor() noexcept { return *compositor_; }

    [[nodiscard]] std::shared_ptr<Published> published() const override { return published_; }
    contract::Value call(std::string_view method, std::span<const contract::Value> args) override;

private:
    explicit CompositorService(std::shared_ptr<Compositor> compositor)
        : compositor_(std::move(compositor)) {}

    void republish();

    std::shared_ptr<Compositor> compositor_;
    std::shared_ptr<Published> published_;
    std::function<void()> follower_;
};

} // namespace lunebar::services::compositor
