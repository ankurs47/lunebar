#include "lunebar/fakes/fake_object.hpp"

#include <giomm/dbusintrospection.h>
#include <giomm/dbusmethodinvocation.h>
#include <glibmm/variant.h>

#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace lunebar::fakes {

namespace {

constexpr auto kProperties = "org.freedesktop.DBus.Properties";

/// Parsed GVariant text; `g_variant_parse` gives a reference of its own, which `Variant` adopts.
Glib::VariantBase parsed(const std::string& text) {
    GError* error = nullptr;
    auto* const value = g_variant_parse(nullptr, text.c_str(), nullptr, nullptr, &error);
    if (value == nullptr) {
        throw Glib::Error(error);
    }
    return Glib::VariantBase(value, false);
}

void announce(const platform::dbus::Connection& connection, const std::string& path,
              const std::string& iface, const std::string& name, const Glib::VariantBase& value,
              bool invalidate) {
    std::map<Glib::ustring, Glib::VariantBase> changed;
    std::vector<Glib::ustring> invalidated;
    if (invalidate) {
        invalidated.emplace_back(name);
    } else {
        changed.emplace(name, Glib::Variant<Glib::VariantBase>::create(value));
    }
    connection->emit_signal(
        path, kProperties, "PropertiesChanged", {},
        Glib::VariantContainerBase::create_tuple(
            {Glib::Variant<Glib::ustring>::create(iface),
             Glib::Variant<std::map<Glib::ustring, Glib::VariantBase>>::create(changed),
             Glib::Variant<std::vector<Glib::ustring>>::create(invalidated)}));
}

} // namespace

struct FakeObject::Script {
    struct Error {
        std::string name;
        std::string message;
    };
    using Invocation = Glib::RefPtr<Gio::DBus::MethodInvocation>;

    std::map<std::string, Glib::VariantBase> replies;
    std::map<std::string, Error> errors;
    std::map<std::string, Glib::VariantBase> properties;
    std::vector<std::string> calls;
    std::set<std::string> held;
    std::vector<std::pair<std::string, Invocation>> pending;

    void call(const std::string& method, const Glib::VariantContainerBase& params,
              const Invocation& invocation) {
        calls.push_back(method + " " + params.print());
        if (held.contains(method)) {
            pending.emplace_back(method, invocation);
        } else {
            answer(method, invocation);
        }
    }

    // The error the test set, else the reply it set, else the empty tuple.
    void answer(const std::string& method, const Invocation& invocation) const {
        if (const auto error = errors.find(method); error != errors.end()) {
            g_dbus_method_invocation_return_dbus_error(
                invocation->gobj(), error->second.name.c_str(), error->second.message.c_str());
            return;
        }
        const auto found = replies.find(method);
        invocation->return_value(
            found == replies.end()
                ? Glib::VariantContainerBase::create_tuple(std::vector<Glib::VariantBase>{})
                : Glib::VariantBase::cast_dynamic<Glib::VariantContainerBase>(found->second));
    }
};

FakeObject::FakeObject(platform::dbus::Connection connection, std::string path,
                       std::string_view xml)
    : connection_(std::move(connection)), path_(std::move(path)),
      script_(std::make_shared<Script>()) {
    const auto node = Gio::DBus::NodeInfo::create_for_xml(Glib::ustring(xml.data(), xml.size()));
    const auto* const listed = node->gobj()->interfaces;
    if (listed == nullptr || listed[0] == nullptr) {
        throw std::invalid_argument("no interface");
    }
    iface_ = listed[0]->name;
    const auto interfaces = node->lookup_interface(iface_);
    const auto script = script_;
    const auto conn = connection_;
    const auto path_copy = path_;
    const auto iface = iface_;
    vtable_ = std::make_unique<Gio::DBus::InterfaceVTable>(
        [script](const platform::dbus::Connection&, const Glib::ustring&, const Glib::ustring&,
                 const Glib::ustring&, const Glib::ustring& method,
                 const Glib::VariantContainerBase& params,
                 const Glib::RefPtr<Gio::DBus::MethodInvocation>& invocation) {
            script->call(method, params, invocation);
        },
        [script](Glib::VariantBase& property, const platform::dbus::Connection&,
                 const Glib::ustring&, const Glib::ustring&, const Glib::ustring&,
                 const Glib::ustring& name) {
            const auto found = script->properties.find(name);
            property = found != script->properties.end()
                           ? found->second
                           : Glib::VariantBase(Glib::Variant<bool>::create(false));
        },
        [script, conn, path_copy,
         iface](const platform::dbus::Connection&, const Glib::ustring&, const Glib::ustring&,
                const Glib::ustring&, const Glib::ustring& name, const Glib::VariantBase& value) {
            script->calls.push_back("set " + std::string(name) + " " + value.print());
            script->properties.insert_or_assign(name, value);
            announce(conn, path_copy, iface, name, value, false);
            return true;
        });
    registration_ = connection_->register_object(path_, interfaces, *vtable_);
}

FakeObject::~FakeObject() {
    // A call held and never released would stay unanswered, and GIO leaks it with its message.
    for (auto& [method, invocation] : std::exchange(script_->pending, {})) {
        script_->answer(method, invocation);
    }
    connection_->unregister_object(registration_);
}

void FakeObject::reply(const std::string& method, const std::string& text) {
    auto value = parsed(text);
    // The method handler answers with it as the tuple of the out arguments.
    if (!value.get_type().is_subtype_of(Glib::VariantType("r"))) {
        throw std::invalid_argument("a reply is the tuple of the out arguments, as in `(1,)`");
    }
    script_->replies.insert_or_assign(method, std::move(value));
}

void FakeObject::reply_error(const std::string& method, const std::string& name,
                             const std::string& message) {
    script_->errors.insert_or_assign(method, Script::Error{.name = name, .message = message});
}

void FakeObject::hold(const std::string& method) {
    script_->held.insert(method);
}

void FakeObject::release(const std::string& method) {
    script_->held.erase(method);
    auto& pending = script_->pending;
    for (auto& [held, invocation] : std::exchange(pending, {})) {
        if (held == method) {
            script_->answer(held, invocation);
        } else {
            pending.emplace_back(held, std::move(invocation));
        }
    }
}

void FakeObject::emit_signal(const std::string& signal, const std::string& text) {
    const auto params = parsed(text);
    connection_->emit_signal(path_, iface_, signal, {},
                             Glib::VariantBase::cast_dynamic<Glib::VariantContainerBase>(params));
}

void FakeObject::set_property(const std::string& name, const std::string& text, bool invalidate) {
    const auto value = parsed(text);
    script_->properties.insert_or_assign(name, value);
    announce(connection_, path_, iface_, name, value, invalidate);
}

std::vector<std::string> FakeObject::calls() const {
    return script_->calls;
}

} // namespace lunebar::fakes
