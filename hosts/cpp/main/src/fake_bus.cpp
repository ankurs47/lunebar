#include "fake_bus.hpp"

#include "lunebar/contract/host_error.hpp"

#include <glibmm/error.h>

namespace lunebar::app {

using contract::HostError;
using contract::Value;

namespace {

/// A GLib failure as the host error JS sees.
template <typename Work> auto guarded(Work&& work) {
    try {
        return std::forward<Work>(work)();
    } catch (const Glib::Error& error) {
        throw HostError::failed(error.what());
    } catch (const std::invalid_argument& error) {
        throw HostError::failed(error.what());
    }
}

} // namespace

Value FakeBus::start(platform::dbus::Buses& buses) {
    if (running_) {
        throw HostError::failed("the service is running already");
    }
    auto bus = fakes::PrivateBus::start();
    if (!bus) {
        throw HostError::failed("can't run dbus-daemon");
    }
    auto server = bus->connect();
    auto service = std::make_unique<fakes::FakeService>(server);
    buses.use_private(bus->connect());
    running_.emplace(Running{std::move(*bus), std::move(server), std::move(service), {}});
    return Value::object({{"name", Value(fakes::kName)},
                          {"path", Value(fakes::kPath)},
                          {"manager", Value(fakes::kManagerPath)}});
}

FakeBus::Running& FakeBus::running() {
    if (!running_) {
        throw HostError::failed("no service");
    }
    return *running_;
}

fakes::FakeObject& FakeBus::object_at(const std::string& path) {
    auto& objects = running().objects;
    const auto found = objects.find(path);
    if (found == objects.end()) {
        throw HostError::failed("no object there");
    }
    return *found->second;
}

void FakeBus::own(bool owned) {
    running().service->own_name(owned);
}

void FakeBus::count(std::uint32_t count) {
    running().service->set_count(count);
}

void FakeBus::server(std::string name) {
    running().service->set_server(std::move(name));
}

void FakeBus::object(const std::string& path, std::string_view xml) {
    auto& now = running();
    // The old one goes first: two cannot be at one path.
    now.objects.erase(path);
    guarded([&] {
        now.objects.emplace(path, std::make_unique<fakes::FakeObject>(now.server, path, xml));
    });
}

void FakeBus::reply(const std::string& path, const std::string& method, const std::string& text) {
    guarded([&] { object_at(path).reply(method, text); });
}

void FakeBus::property(const std::string& path, const std::string& name, const std::string& text,
                       bool invalidate) {
    guarded([&] { object_at(path).set_property(name, text, invalidate); });
}

Value FakeBus::calls(const std::string& path) {
    contract::ValueArray made;
    for (auto& call : object_at(path).calls()) {
        made.emplace_back(std::move(call));
    }
    return Value::array(std::move(made));
}

} // namespace lunebar::app
