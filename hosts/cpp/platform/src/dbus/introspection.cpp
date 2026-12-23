#include "lunebar/platform/dbus/introspection.hpp"

#include <gio/gio.h>

#include <memory>

namespace lunebar::platform::dbus {

namespace {

struct UnrefNode {
    void operator()(GDBusNodeInfo* node) const noexcept { g_dbus_node_info_unref(node); }
};

using Node = std::unique_ptr<GDBusNodeInfo, UnrefNode>;

template <typename Entry> auto each(Entry** entries) {
    std::vector<Entry*> found;
    for (Entry** at = entries; at != nullptr && *at != nullptr; ++at) {
        found.push_back(*at);
    }
    return found;
}

} // namespace

std::expected<std::optional<Interface>, std::string> Interface::parse(std::string_view xml,
                                                                      std::string_view name) {
    GError* failure = nullptr;
    const std::string text(xml);
    const Node node(g_dbus_node_info_new_for_xml(text.c_str(), &failure));
    if (!node) {
        auto message = "bad introspection XML: " + std::string(failure->message);
        g_error_free(failure);
        return std::unexpected(std::move(message));
    }
    const std::string wanted(name);
    GDBusInterfaceInfo* const info = g_dbus_node_info_lookup_interface(node.get(), wanted.c_str());
    if (info == nullptr) {
        return std::optional<Interface>();
    }
    Interface interface;
    for (const auto* method : each(info->methods)) {
        auto& inputs = interface.methods_[method->name];
        for (const auto* arg : each(method->in_args)) {
            inputs.emplace_back(arg->signature);
        }
    }
    for (const auto* property : each(info->properties)) {
        interface.properties_[property->name] = {
            .signature = property->signature,
            .writable = (property->flags & G_DBUS_PROPERTY_INFO_FLAGS_WRITABLE) != 0};
    }
    return interface;
}

const std::vector<std::string>* Interface::inputs(const std::string& method) const {
    const auto found = methods_.find(method);
    return found == methods_.end() ? nullptr : &found->second;
}

const Interface::Property* Interface::property(const std::string& name) const {
    const auto found = properties_.find(name);
    return found == properties_.end() ? nullptr : &found->second;
}

} // namespace lunebar::platform::dbus
