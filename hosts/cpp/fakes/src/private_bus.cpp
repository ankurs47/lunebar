#include "lunebar/fakes/private_bus.hpp"

#include "lunebar/core/log.hpp"

#include <giomm/datainputstream.h>
#include <giomm/dbuserror.h>
#include <giomm/dbusinterfacevtable.h>
#include <giomm/dbusintrospection.h>
#include <giomm/dbusmethodinvocation.h>
#include <glibmm/variant.h>

#include <map>

namespace lunebar::fakes {

namespace {

constexpr auto kXml = R"(<node>
  <interface name="org.lunebar.Test">
    <method name="Add">
      <arg type="i" direction="in"/><arg type="i" direction="in"/><arg type="i" direction="out"/>
    </method>
    <method name="Pair">
      <arg type="s" direction="in"/><arg type="s" direction="out"/><arg type="u" direction="out"/>
    </method>
    <method name="Emit"><arg type="s" direction="in"/></method>
    <method name="Fail"/>
    <method name="GetServerInformation">
      <arg type="s" direction="out"/><arg type="s" direction="out"/>
      <arg type="s" direction="out"/><arg type="s" direction="out"/>
    </method>
    <signal name="Ping"><arg type="s"/></signal>
    <property name="Count" type="u" access="readwrite"/>
    <property name="Name" type="s" access="read"/>
  </interface>
  <interface name="org.freedesktop.DBus.ObjectManager">
    <method name="GetManagedObjects"><arg type="a{oa{sa{sv}}}" direction="out"/></method>
    <signal name="InterfacesAdded"><arg type="o"/><arg type="a{sa{sv}}"/></signal>
    <signal name="InterfacesRemoved"><arg type="o"/><arg type="as"/></signal>
  </interface>
</node>)";

constexpr auto kManager = "org.freedesktop.DBus.ObjectManager";

constexpr auto kProperties = "org.freedesktop.DBus.Properties";

void announce_count(const platform::dbus::Connection& connection, std::uint32_t count) {
    const std::map<Glib::ustring, Glib::VariantBase> changed{
        {"Count", Glib::Variant<std::uint32_t>::create(count)}};
    const auto params = Glib::VariantContainerBase::create_tuple(
        {Glib::Variant<Glib::ustring>::create(kName),
         Glib::Variant<std::map<Glib::ustring, Glib::VariantBase>>::create(changed),
         Glib::Variant<std::vector<Glib::ustring>>::create({})});
    connection->emit_signal(kPath, kProperties, "PropertiesChanged", {}, params);
}

// What a notification daemon answers: its name, vendor, version and protocol version.
Glib::VariantContainerBase server_information(const std::string& name) {
    const auto text = [](const char* value) { return Glib::Variant<Glib::ustring>::create(value); };
    return Glib::VariantContainerBase::create_tuple(
        {Glib::Variant<Glib::ustring>::create(name), text("lunebar"), text("0"), text("1.2")});
}

void answer(const platform::dbus::Connection& connection, const std::string& server,
            const Glib::ustring& method, const Glib::VariantContainerBase& params,
            const Glib::RefPtr<Gio::DBus::MethodInvocation>& invocation) {
    if (method == "GetServerInformation") {
        invocation->return_value(server_information(server));
    } else if (method == "Add") {
        Glib::Variant<std::int32_t> a;
        Glib::Variant<std::int32_t> b;
        params.get_child(a, 0);
        params.get_child(b, 1);
        invocation->return_value(Glib::VariantContainerBase::create_tuple(
            Glib::Variant<std::int32_t>::create(a.get() + b.get())));
    } else if (method == "Pair") {
        Glib::Variant<Glib::ustring> text;
        params.get_child(text, 0);
        invocation->return_value(Glib::VariantContainerBase::create_tuple(
            {text, Glib::Variant<std::uint32_t>::create(
                       static_cast<std::uint32_t>(text.get().bytes()))}));
    } else if (method == "Emit") {
        connection->emit_signal(kPath, kName, "Ping", {}, params);
        invocation->return_value(Glib::VariantContainerBase());
    } else {
        invocation->return_error(Gio::DBus::Error(Gio::DBus::Error::FAILED, "it failed"));
    }
}

} // namespace

std::optional<PrivateBus> PrivateBus::start() {
    Glib::RefPtr<Gio::Subprocess> daemon;
    try {
        daemon =
            Gio::Subprocess::create({"dbus-daemon", "--session", "--nofork", "--print-address=1"},
                                    Gio::Subprocess::Flags::STDOUT_PIPE);
    } catch (const Glib::Error&) {
        return std::nullopt;
    }
    const auto lines = Gio::DataInputStream::create(daemon->get_stdout_pipe());
    std::string address;
    try {
        lines->read_line(address);
    } catch (const Glib::Error&) {
        address.clear();
    }
    if (address.empty()) {
        daemon->force_exit();
        return std::nullopt;
    }
    return PrivateBus(std::move(daemon), std::move(address));
}

PrivateBus::~PrivateBus() {
    if (daemon_) {
        daemon_->force_exit();
        try {
            daemon_->wait();
        } catch (const Glib::Error& error) {
            core::log_debug("test", "the daemon was gone already: {}", error.what());
        }
    }
}

platform::dbus::Connection PrivateBus::connect() const {
    return Gio::DBus::Connection::create_for_address_sync(
        address_, Gio::DBus::ConnectionFlags::AUTHENTICATION_CLIENT |
                      Gio::DBus::ConnectionFlags::MESSAGE_BUS_CONNECTION);
}

FakeService::FakeService(platform::dbus::Connection connection)
    : connection_(std::move(connection)) {
    const auto node = Gio::DBus::NodeInfo::create_for_xml(kXml);
    const auto count = count_;
    const auto server = server_;
    const auto conn = connection_;
    // The registration points into the vtable, so it lives as long as the registration does.
    vtable_ = std::make_unique<Gio::DBus::InterfaceVTable>(
        [conn, server](const platform::dbus::Connection&, const Glib::ustring&,
                       const Glib::ustring&, const Glib::ustring&, const Glib::ustring& method,
                       const Glib::VariantContainerBase& params,
                       const Glib::RefPtr<Gio::DBus::MethodInvocation>& invocation) {
            answer(conn, *server, method, params, invocation);
        },
        [count, server](Glib::VariantBase& property, const platform::dbus::Connection&,
                        const Glib::ustring&, const Glib::ustring&, const Glib::ustring&,
                        const Glib::ustring& name) {
            property = name == "Count"
                           ? Glib::VariantBase(Glib::Variant<std::uint32_t>::create(*count))
                           : Glib::VariantBase(Glib::Variant<Glib::ustring>::create(*server));
        },
        [count, conn](const platform::dbus::Connection&, const Glib::ustring&, const Glib::ustring&,
                      const Glib::ustring&, const Glib::ustring&, const Glib::VariantBase& value) {
            if (value.get_type_string() != "u") {
                return false;
            }
            *count = Glib::VariantBase::cast_dynamic<Glib::Variant<std::uint32_t>>(value).get();
            announce_count(conn, *count);
            return true;
        });
    registration_ = connection_->register_object(kPath, node->lookup_interface(kName), *vtable_);
    manager_vtable_ = std::make_unique<Gio::DBus::InterfaceVTable>(
        [count](const platform::dbus::Connection&, const Glib::ustring&, const Glib::ustring&,
                const Glib::ustring&, const Glib::ustring&, const Glib::VariantContainerBase&,
                const Glib::RefPtr<Gio::DBus::MethodInvocation>& invocation) {
            // The one object, with its properties.
            auto* const objects = g_variant_new_parsed(
                "({%o: {%s: {'Count': <%u>, 'Name': <'test'>}}},)", kPath, kName, *count);
            invocation->return_value(Glib::VariantContainerBase(objects, false));
        });
    manager_registration_ = connection_->register_object(
        kManagerPath, node->lookup_interface(kManager), *manager_vtable_);
}

FakeService::~FakeService() {
    name_.reset();
    connection_->unregister_object(manager_registration_);
    connection_->unregister_object(registration_);
}

void FakeService::own_name(bool owned) {
    name_.reset();
    if (owned) {
        name_.emplace(connection_, kName, [](bool) {});
    }
}

void FakeService::set_count(std::uint32_t count) {
    *count_ = count;
    announce_count(connection_, count);
}

} // namespace lunebar::fakes
