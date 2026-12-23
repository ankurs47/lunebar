#include "lunebar/platform/dbus/exported.hpp"

#include <giomm/dbusintrospection.h>

#include <stdexcept>

namespace lunebar::platform::dbus {

// What the callbacks reach: dropped with the object, whose registration may outlive a call that is
// being answered.
struct ExportedObject::Handlers {
    OnCall on_call;
    OnProperty on_property;
};

ExportedObject::ExportedObject(Connection connection, std::string path, std::string_view xml,
                               OnCall on_call, OnProperty on_property)
    : connection_(std::move(connection)), path_(std::move(path)),
      handlers_(std::make_shared<Handlers>(std::move(on_call), std::move(on_property))) {
    const auto node = Gio::DBus::NodeInfo::create_for_xml(Glib::ustring(xml.data(), xml.size()));
    const auto* const listed = node->gobj()->interfaces;
    if (listed == nullptr || listed[0] == nullptr) {
        throw std::invalid_argument("no interface");
    }
    iface_ = listed[0]->name;
    const std::weak_ptr<Handlers> weak = handlers_;
    vtable_ = std::make_unique<Gio::DBus::InterfaceVTable>(
        [weak](const Connection&, const Glib::ustring& sender, const Glib::ustring&,
               const Glib::ustring&, const Glib::ustring& method,
               const Glib::VariantContainerBase& parameters, const Invocation& invocation) {
            if (const auto handlers = weak.lock()) {
                handlers->on_call(sender.raw(), method.raw(), parameters, invocation);
            }
        },
        [weak](Glib::VariantBase& property, const Connection&, const Glib::ustring&,
               const Glib::ustring&, const Glib::ustring&, const Glib::ustring& name) {
            if (const auto handlers = weak.lock()) {
                property = handlers->on_property(name.raw());
            }
        });
    registration_ = connection_->register_object(path_, node->lookup_interface(iface_), *vtable_);
}

ExportedObject::~ExportedObject() {
    connection_->unregister_object(registration_);
}

void ExportedObject::emit(const std::string& name,
                          const Glib::VariantContainerBase& parameters) const {
    connection_->emit_signal(path_, iface_, name, {}, parameters);
}

} // namespace lunebar::platform::dbus
