#pragma once

#include "lunebar/platform/dbus/bus.hpp"

#include <giomm/dbusinterfacevtable.h>
#include <giomm/dbusmethodinvocation.h>
#include <glibmm/variant.h>

#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace lunebar::platform::dbus {

/// An object the bar serves on a connection, from introspection XML: each call is handed to
/// `on_call`, which answers it (now, or later through the invocation), and each property read to
/// `on_property`. Unexported when dropped, after which nothing is handed over.
class ExportedObject {
public:
    using Invocation = Glib::RefPtr<Gio::DBus::MethodInvocation>;
    using OnCall = std::function<void(std::string_view sender, std::string_view method,
                                      const Glib::VariantContainerBase& parameters,
                                      const Invocation& invocation)>;
    using OnProperty = std::function<Glib::VariantBase(std::string_view name)>;

    /// The first interface of `xml` at `path`. Throws `Glib::Error` for XML GLib refuses, or a
    /// path another object holds.
    ExportedObject(Connection connection, std::string path, std::string_view xml, OnCall on_call,
                   OnProperty on_property);
    ~ExportedObject();

    ExportedObject(const ExportedObject&) = delete;
    ExportedObject& operator=(const ExportedObject&) = delete;
    ExportedObject(ExportedObject&&) = delete;
    ExportedObject& operator=(ExportedObject&&) = delete;

    /// Sends the signal `name` of the interface to every client.
    void emit(const std::string& name, const Glib::VariantContainerBase& parameters) const;

private:
    struct Handlers;
    Connection connection_;
    std::string path_;
    std::string iface_;
    std::shared_ptr<Handlers> handlers_;
    std::unique_ptr<Gio::DBus::InterfaceVTable> vtable_;
    unsigned registration_ = 0;
};

} // namespace lunebar::platform::dbus
