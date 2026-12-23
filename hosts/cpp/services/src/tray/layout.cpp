#include "lunebar/services/tray/layout.hpp"

#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/services/tray/icons.hpp"

#include <glibmm/variant.h>

namespace lunebar::services::tray {

namespace {

using platform::dbus::Properties;
using platform::dbus::property_as;
using platform::dbus::property_text;

constexpr std::string_view kNodeType = "(ia{sv}av)";

bool is_node(const Glib::VariantBase& value) {
    return value && value.get_type_string() == kNodeType;
}

Glib::VariantContainerBase container(const Glib::VariantBase& value) {
    return Glib::VariantBase::cast_dynamic<Glib::VariantContainerBase>(value);
}

// The `a{sv}` as properties, their values unboxed.
Properties properties_of(const Glib::VariantBase& dictionary) {
    Properties properties;
    const auto entries = container(dictionary);
    for (gsize at = 0; at < entries.get_n_children(); ++at) {
        const auto pair = container(entries.get_child(at));
        const auto key =
            Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(pair.get_child(0));
        properties.insert_or_assign(key.get().raw(), platform::dbus::unboxed(pair.get_child(1)));
    }
    return properties;
}

std::vector<MenuEntry> entries_of(const Glib::VariantBase& boxed_nodes,
                                  const std::filesystem::path& folder);

std::optional<MenuEntry> entry_of(const Glib::VariantBase& node,
                                  const std::filesystem::path& folder) {
    if (!is_node(node)) {
        return std::nullopt;
    }
    const auto parts = container(node);
    const auto properties = properties_of(parts.get_child(1));
    if (!property_as<bool>(properties, "visible").value_or(true)) {
        return std::nullopt;
    }
    MenuEntry entry;
    entry.id = Glib::VariantBase::cast_dynamic<Glib::Variant<gint32>>(parts.get_child(0)).get();
    entry.children = entries_of(parts.get_child(2), folder);
    const auto toggle = property_text(properties, "toggle-type");
    if (toggle == "checkmark") {
        entry.toggle = "check";
    } else if (toggle == "radio") {
        entry.toggle = "radio";
    }
    entry.label =
        without_mnemonics(property_as<Glib::ustring>(properties, "label").value_or("").raw());
    entry.icon = property_text(properties, "icon-name");
    if (!entry.icon) {
        const auto data = property_as<std::vector<guchar>>(properties, "icon-data");
        if (data && !data->empty()) {
            entry.icon = write_png_data(
                {reinterpret_cast<const char*>(data->data()), data->size()}, // NOLINT
                folder);
        }
    }
    entry.enabled = property_as<bool>(properties, "enabled").value_or(true);
    entry.separator = property_text(properties, "type") == "separator";
    entry.checked =
        entry.toggle.has_value() && property_as<gint32>(properties, "toggle-state") == 1;
    entry.submenu =
        !entry.children.empty() || property_text(properties, "children-display") == "submenu";
    return entry;
}

// The `av` of nodes.
std::vector<MenuEntry> entries_of(const Glib::VariantBase& boxed_nodes,
                                  const std::filesystem::path& folder) {
    std::vector<MenuEntry> entries;
    const auto list = container(boxed_nodes);
    for (gsize at = 0; at < list.get_n_children(); ++at) {
        if (auto entry = entry_of(platform::dbus::unboxed(list.get_child(at)), folder)) {
            entries.push_back(std::move(*entry));
        }
    }
    return entries;
}

} // namespace

std::vector<MenuEntry> layout_children(const Glib::VariantBase& node,
                                       const std::filesystem::path& folder) {
    if (!is_node(node)) {
        return {};
    }
    return entries_of(container(node).get_child(2), folder);
}

std::string without_mnemonics(std::string_view label) {
    std::string out;
    out.reserve(label.size());
    for (std::size_t at = 0; at < label.size(); ++at) {
        if (label[at] != '_') {
            out.push_back(label[at]);
        } else if (at + 1 < label.size() && label[at + 1] == '_') {
            out.push_back('_');
            ++at;
        }
    }
    return out;
}

} // namespace lunebar::services::tray
