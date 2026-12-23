#include "lunebar/platform/dbus/json_proxy.hpp"

#include "lunebar/platform/dbus/properties.hpp"

#include <chrono>
#include <format>

namespace lunebar::platform::dbus {

using namespace std::chrono_literals;

namespace {

constexpr auto kOpenTimeout = 10s;
constexpr auto kIntrospectable = "org.freedesktop.DBus.Introspectable";

std::vector<Json> values_of(const Glib::VariantContainerBase& values) {
    return results(const_cast<GVariant*>(values.gobj())); // NOLINT: results only reads
}

} // namespace

struct JsonProxy::Known {
    std::shared_ptr<const Interface> interface;
};

JsonProxy::JsonProxy(WatchedProxy watched)
    : watched_(std::move(watched)), known_(std::make_shared<Known>()) {
}

core::Task<std::unique_ptr<JsonProxy>> JsonProxy::open(core::Scheduler& scheduler,
                                                       Connection connection, Object at,
                                                       OnProperties on_properties,
                                                       OnSignal on_signal, std::stop_token stop) {
    auto proxy = co_await make_proxy(scheduler, std::move(connection), std::move(at),
                                     Gio::DBus::ProxyFlags::GET_INVALIDATED_PROPERTIES,
                                     kOpenTimeout, std::move(stop));
    // The handlers go with the watched proxy, so the raw pointer to the proxy they hear from
    // outlives them.
    const auto* const raw = proxy.get();
    auto watched =
        WatchedProxy(std::move(proxy))
            .on_properties_changed([raw, on_properties = std::move(on_properties)] {
                on_properties(cached_json(*raw));
            })
            .on_signal([on_signal = std::move(on_signal)](
                           std::string_view name, const Glib::VariantContainerBase& parameters) {
                on_signal(name, Json(values_of(parameters)));
            });
    co_return std::unique_ptr<JsonProxy>(new JsonProxy(std::move(watched)));
}

Json JsonProxy::properties() const {
    return cached_json(*watched_.proxy());
}

core::Task<std::shared_ptr<const Interface>> JsonProxy::introspected(core::Scheduler* scheduler,
                                                                     Proxy proxy,
                                                                     std::shared_ptr<Known> known,
                                                                     std::stop_token stop) {
    if (known->interface) {
        co_return known->interface;
    }
    const auto reply = co_await dbus::call(
        *scheduler, proxy->get_connection(),
        {.name = proxy->get_name(), .path = proxy->get_object_path(), .iface = kIntrospectable},
        "Introspect", {}, CallMode::NoAutoStart, std::move(stop));
    Glib::Variant<Glib::ustring> xml;
    if (reply.get_type_string() == "(s)") {
        reply.get_child(xml, 0);
    }
    if (!xml) {
        throw core::Error::failed("Introspect answered something else");
    }
    const std::string iface = proxy->get_interface_name();
    auto parsed = Interface::parse(xml.get().raw(), iface);
    if (!parsed) {
        throw core::Error::failed(parsed.error());
    }
    if (!*parsed) {
        throw core::Error::failed(
            std::format("{} has no interface {}", proxy->get_object_path().raw(), iface));
    }
    known->interface = std::make_shared<const Interface>(std::move(**parsed));
    co_return known->interface;
}

core::Task<std::vector<Json>> JsonProxy::call_method(core::Scheduler* scheduler, Proxy proxy,
                                                     std::shared_ptr<Known> known,
                                                     std::string method, std::vector<Json> args,
                                                     std::stop_token stop) {
    const auto interface = co_await introspected(scheduler, proxy, known, stop);
    const auto* const inputs = interface->inputs(method);
    if (inputs == nullptr) {
        throw core::Error::failed(
            std::format("{} has no method {}", proxy->get_interface_name().raw(), method));
    }
    auto params = arguments(args, *inputs);
    if (!params) {
        throw core::Error::failed(std::format("{}: {}", method, params.error()));
    }
    const auto reply = co_await call_on(*scheduler, proxy, method,
                                        Glib::VariantContainerBase(params->get(), true), stop);
    co_return values_of(reply);
}

core::Task<void> JsonProxy::set_property_of(core::Scheduler* scheduler, Proxy proxy,
                                            std::shared_ptr<Known> known, std::string property,
                                            Json value, std::stop_token stop) {
    const auto interface = co_await introspected(scheduler, proxy, known, stop);
    const auto* const declared = interface->property(property);
    if (declared == nullptr || !declared->writable) {
        throw core::Error::failed(std::format("{} isn't a writable property", property));
    }
    if (g_variant_type_string_is_valid(declared->signature.c_str()) == 0) {
        throw core::Error::failed(std::format("{} has a bad type", property));
    }
    auto converted = from_json(value, G_VARIANT_TYPE(declared->signature.c_str()));
    if (!converted) {
        throw core::Error::failed(std::format("{}: {}", property, converted.error()));
    }
    co_await set_property(*scheduler, std::move(proxy), property,
                          Glib::VariantBase(converted->get(), true), std::move(stop));
}

core::Task<std::vector<Json>> JsonProxy::call(core::Scheduler& scheduler, std::string method,
                                              std::vector<Json> args, std::stop_token stop) const {
    return call_method(&scheduler, watched_.proxy(), known_, std::move(method), std::move(args),
                       std::move(stop));
}

core::Task<void> JsonProxy::set(core::Scheduler& scheduler, std::string property, Json value,
                                std::stop_token stop) const {
    return set_property_of(&scheduler, watched_.proxy(), known_, std::move(property),
                           std::move(value), std::move(stop));
}

} // namespace lunebar::platform::dbus
