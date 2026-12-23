#include "lunebar/platform/dbus/properties.hpp"

namespace lunebar::platform::dbus {

namespace {

constexpr auto kProperties = "org.freedesktop.DBus.Properties";

Object properties_of(const Proxy& proxy) {
    return {.name = proxy->get_name(), .path = proxy->get_object_path(), .iface = kProperties};
}

Glib::VariantContainerBase tuple_of(const Proxy& proxy, const std::string& property,
                                    std::optional<Glib::VariantBase> boxed) {
    std::vector<Glib::VariantBase> items{
        Glib::Variant<Glib::ustring>::create(proxy->get_interface_name()),
        Glib::Variant<Glib::ustring>::create(property)};
    if (boxed) {
        items.push_back(Glib::Variant<Glib::VariantBase>::create(*boxed));
    }
    return Glib::VariantContainerBase::create_tuple(items);
}

} // namespace

Glib::VariantBase unboxed(Glib::VariantBase value) {
    while (value && value.get_type_string() == "v") {
        value = Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::VariantBase>>(value).get();
    }
    return value;
}

std::map<std::string, Glib::VariantBase> cached_all(const Gio::DBus::Proxy& proxy) {
    std::map<std::string, Glib::VariantBase> all;
    for (const auto& name : proxy.get_cached_property_names()) {
        if (auto value = cached_property(proxy, name)) {
            all.emplace(name.raw(), std::move(value));
        }
    }
    return all;
}

Json cached_json(const Gio::DBus::Proxy& proxy) {
    Json all = Json::object();
    for (const auto& [name, value] : cached_all(proxy)) {
        all[name] = to_json(const_cast<GVariant*>(value.gobj())); // NOLINT: to_json only reads
    }
    return all;
}

core::Task<void> set_property(core::Scheduler& scheduler, Proxy proxy, std::string property,
                              Glib::VariantBase value, std::stop_token stop) {
    auto params = tuple_of(proxy, property, std::move(value));
    (void)co_await call(scheduler, proxy->get_connection(), properties_of(proxy), "Set",
                        std::move(params), CallMode::NoAutoStart, std::move(stop));
}

core::Task<Glib::VariantBase> get_property(core::Scheduler& scheduler, Proxy proxy,
                                           std::string property, std::stop_token stop) {
    auto params = tuple_of(proxy, property, std::nullopt);
    const auto reply =
        co_await call(scheduler, proxy->get_connection(), properties_of(proxy), "Get",
                      std::move(params), CallMode::NoAutoStart, std::move(stop));
    Glib::Variant<Glib::VariantBase> boxed;
    if (reply.get_type_string() == "(v)") {
        reply.get_child(boxed, 0);
    }
    if (!boxed) {
        throw core::Error::failed("Get answered with another type");
    }
    co_return unboxed(boxed.get());
}

} // namespace lunebar::platform::dbus
