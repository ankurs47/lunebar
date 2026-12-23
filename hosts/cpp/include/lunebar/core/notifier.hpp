#pragma once

#include <cstdint>
#include <functional>
#include <string_view>

namespace lunebar::core {

/// Desktop notifications, which the bar shows when an edit to the config didn't load (the
/// session's notification daemon in the bar, a fake in tests).
class Notifier {
public:
    virtual ~Notifier() = default;

    /// Tells the id the notification got (0 when it could not be shown), which a later `show`
    /// replaces and `close` takes down. `replaces` is 0 for a new one.
    using Shown = std::move_only_function<void(std::uint32_t id)>;
    virtual void show(std::uint32_t replaces, std::string_view summary, std::string_view body,
                      Shown shown) = 0;

    virtual void close(std::uint32_t id) = 0;
};

} // namespace lunebar::core
