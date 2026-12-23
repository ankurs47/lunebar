#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/services/bluetooth/bluez.hpp"
#include "lunebar/services/bluetooth/convert.hpp"

namespace lunebar::services::bluetooth {

namespace dbus = platform::dbus;

// Keeps a session on the adapter while held and powered: started when wanted, on the new adapter
// when it changes, ended when let go. A session on an adapter powered off or gone ended with it in
// BlueZ.
void Bluez::keep_discovery(const std::optional<std::string>& adapter, bool powered) {
    const auto wanted = powered && follow_.discovery ? adapter : std::nullopt;
    if (discovering_on_ == wanted) {
        return;
    }
    const auto running = std::exchange(discovering_on_, wanted);
    if (running && powered) {
        call_adapter(*running, "StopDiscovery", false);
    }
    if (wanted) {
        call_adapter(*wanted, "StartDiscovery", true);
    }
}

void Bluez::call_adapter(const std::string& path, std::string method, bool start) {
    const auto client = this->client();
    if (!client) {
        return;
    }
    calls_.spawn(&Bluez::adapter_call, weak_from_this(), &scheduler_, client->get_connection(),
                 path, std::move(method), start);
}

// One call on an adapter. A failed start is tried again on the next change.
core::Task<void> Bluez::adapter_call(std::stop_token stop, std::weak_ptr<Bluez> weak,
                                     core::Scheduler* scheduler, dbus::Connection connection,
                                     std::string path, std::string method, bool start) {
    bool failed = false;
    try {
        (void)co_await dbus::call(
            *scheduler, std::move(connection),
            {.name = "org.bluez", .path = path, .iface = std::string(kAdapterInterface)}, method,
            Glib::VariantContainerBase(), dbus::CallMode::NoAutoStart, stop);
    } catch (const core::Error& error) {
        failed = true;
        core::log_warn("bluetooth", "{}: {}", method, error.what());
    }
    if (const auto self = weak.lock();
        self && failed && start && !stop.stop_requested() && self->discovering_on_ == path) {
        self->discovering_on_.reset();
    }
}

} // namespace lunebar::services::bluetooth
