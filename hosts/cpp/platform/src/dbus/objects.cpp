#include "lunebar/platform/dbus/objects.hpp"

#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/platform/gio_call.hpp"

#include <algorithm>
#include <chrono>

namespace lunebar::platform::dbus {

using namespace std::chrono_literals;

namespace {

constexpr auto kOpenTimeout = 10s;

// What GLib uses when given none: an object proxy, and a plain proxy per interface.
GType proxy_type(const Glib::RefPtr<Gio::DBus::ObjectManagerClient>& /*client*/,
                 const Glib::ustring& /*path*/, const Glib::ustring& interface) {
    return interface.empty() ? G_TYPE_DBUS_OBJECT_PROXY : G_TYPE_DBUS_PROXY;
}

Json tree_of(Gio::DBus::ObjectManagerClient& client) {
    auto objects = client.get_objects();
    std::ranges::sort(objects, {}, [](const auto& object) { return object->get_object_path(); });
    Json tree = Json::object();
    for (const auto& object : objects) {
        Json interfaces = Json::object();
        for (const auto& interface : object->get_interfaces()) {
            if (const auto proxy = std::dynamic_pointer_cast<Gio::DBus::Proxy>(interface)) {
                interfaces[proxy->get_interface_name().raw()] = cached_json(*proxy);
            }
        }
        tree[object->get_object_path().raw()] = std::move(interfaces);
    }
    return tree;
}

} // namespace

// What a burst of changes shares: whether a report is already queued, and whether anyone listens.
struct Objects::Changes {
    core::Scheduler* scheduler;
    Gio::DBus::ObjectManagerClient* client;
    OnTree on_tree;
    bool pending = false;
    bool alive = true;

    void changed(const std::shared_ptr<Changes>& self) {
        if (std::exchange(pending, true)) {
            return;
        }
        // Idle, not now: a burst (an owner coming back adds every object) is one report.
        scheduler->post([self] {
            self->pending = false;
            if (self->alive) {
                self->on_tree(tree_of(*self->client));
            }
        });
    }
};

Objects::Objects(core::Scheduler& scheduler, Glib::RefPtr<Gio::DBus::ObjectManagerClient> client,
                 OnTree on_tree)
    : client_(std::move(client)),
      changes_(std::make_shared<Changes>(Changes{
          .scheduler = &scheduler, .client = client_.get(), .on_tree = std::move(on_tree)})) {
    const auto changes = changes_;
    const auto changed = [changes] { changes->changed(changes); };
    connections_.push_back(
        client_->signal_object_added().connect([changed](const auto&) { changed(); }));
    connections_.push_back(
        client_->signal_object_removed().connect([changed](const auto&) { changed(); }));
    connections_.push_back(client_->signal_interface_added().connect(
        [changed](const auto&, const auto&) { changed(); }));
    connections_.push_back(client_->signal_interface_removed().connect(
        [changed](const auto&, const auto&) { changed(); }));
    connections_.push_back(client_->signal_interface_proxy_properties_changed().connect(
        [changed](const auto&, const auto&, const auto&, const auto&) { changed(); }));
    connections_.push_back(client_->property_name_owner().signal_changed().connect(changed));
}

Objects::~Objects() {
    changes_->alive = false;
    for (auto& connection : connections_) {
        connection.disconnect();
    }
}

core::Task<std::unique_ptr<Objects>> Objects::open(core::Scheduler& scheduler,
                                                   Connection connection, std::string name,
                                                   std::string path, OnTree on_tree,
                                                   std::stop_token stop) {
    try {
        auto client = co_await gio_call(
            scheduler, kOpenTimeout, std::move(stop),
            [connection, name, path](const Gio::SlotAsyncReady& slot,
                                     const Glib::RefPtr<Gio::Cancellable>& cancel) {
                Gio::DBus::ObjectManagerClient::create(
                    connection, name, path, slot, cancel, &proxy_type,
                    Gio::DBus::ObjectManagerClient::Flags::DO_NOT_AUTO_START);
            },
            [](const Glib::RefPtr<Gio::AsyncResult>& result) {
                return Gio::DBus::ObjectManagerClient::create_finish(result);
            });
        co_return std::unique_ptr<Objects>(
            new Objects(scheduler, std::move(client), std::move(on_tree)));
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::TimedOut) {
            throw core::Error::timed_out("no answer from " + name);
        }
        throw;
    }
}

Json Objects::tree() const {
    return tree_of(*client_);
}

} // namespace lunebar::platform::dbus
