#pragma once

#include "lunebar/platform/dbus/bus.hpp"

#include <glibmm/variant.h>

#include <functional>
#include <string>

namespace lunebar::platform::dbus {

/// Which signals to hear; an empty part matches any.
struct SignalMatch {
    std::string sender;
    std::string iface;
    std::string member;
    std::string path;
};

/// Hears the signals that match until dropped, and nothing after: GIO stops delivering when it
/// unsubscribes.
class SignalSubscription {
public:
    using Handler = std::function<void(const std::string& signal,
                                       const Glib::VariantContainerBase& parameters)>;

    SignalSubscription() = default;
    SignalSubscription(Connection connection, const SignalMatch& match, Handler handler);
    ~SignalSubscription();

    SignalSubscription(SignalSubscription&& other) noexcept;
    SignalSubscription& operator=(SignalSubscription&& other) noexcept;
    SignalSubscription(const SignalSubscription&) = delete;
    SignalSubscription& operator=(const SignalSubscription&) = delete;

private:
    void stop() noexcept;

    Connection connection_;
    unsigned id_ = 0;
};

} // namespace lunebar::platform::dbus
