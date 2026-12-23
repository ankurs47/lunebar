#include "lunebar/platform/dbus/signals.hpp"

#include <utility>

namespace lunebar::platform::dbus {

SignalSubscription::SignalSubscription(Connection connection, const SignalMatch& match,
                                       Handler handler)
    : connection_(std::move(connection)) {
    id_ = connection_->signal_subscribe(
        [handler = std::move(handler)](
            const Connection&, const Glib::ustring&, const Glib::ustring&, const Glib::ustring&,
            const Glib::ustring& signal,
            const Glib::VariantContainerBase& parameters) { handler(signal.raw(), parameters); },
        match.sender, match.iface, match.member, match.path);
}

SignalSubscription::~SignalSubscription() {
    stop();
}

SignalSubscription::SignalSubscription(SignalSubscription&& other) noexcept
    : connection_(std::move(other.connection_)), id_(std::exchange(other.id_, 0)) {
}

SignalSubscription& SignalSubscription::operator=(SignalSubscription&& other) noexcept {
    if (this != &other) {
        stop();
        connection_ = std::move(other.connection_);
        id_ = std::exchange(other.id_, 0);
    }
    return *this;
}

void SignalSubscription::stop() noexcept {
    if (connection_ && id_ != 0) {
        connection_->signal_unsubscribe(id_);
    }
    connection_.reset();
    id_ = 0;
}

} // namespace lunebar::platform::dbus
