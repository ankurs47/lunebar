#include "test_host.hpp"

#include "lunebar/bridge/ipc.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/test_support.hpp"

#include "audio_fake.hpp"
#include "battery_fake.hpp"
#include "bluetooth_fake.hpp"
#include "brightness_fake.hpp"
#include "compositor_fake.hpp"
#include "location_fake.hpp"
#include "media_fake.hpp"
#include "network_fake.hpp"
#include "power_fake.hpp"
#include "sensors_fake.hpp"
#include "system_fake.hpp"
#include "tray_fake.hpp"

#include <gdkmm/display.h>
#include <gtkmm/image.h>
#include <gtkmm/picture.h>

#include <cstdlib>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>

namespace lunebar::app {

using contract::HostError;
using contract::Value;

namespace {

// What `lunebar msg` gets: the value, or the error JS answered with.
core::Task<Value> answered(core::Task<bridge::IpcAnswer> asking) {
    auto answer = co_await std::move(asking);
    if (!answer) {
        throw HostError::failed(answer.error());
    }
    co_return *std::move(answer);
}

std::filesystem::path make_temp_dir() {
    auto pattern = (std::filesystem::temp_directory_path() / "lunebar-test-XXXXXX").string();
    if (mkdtemp(pattern.data()) == nullptr) {
        throw HostError::failed(
            std::format("can't make a temp dir: {}",
                        std::error_code(errno, std::generic_category()).message()));
    }
    return pattern;
}

core::AppEntry app_entry(const Value& value) {
    const auto text = [&](std::string_view key) {
        return std::string(value.get(key).as_str().value_or(""));
    };
    const auto optional_text = [&](std::string_view key) -> std::optional<std::string> {
        if (const auto found = value.get(key).as_str()) {
            return std::string(*found);
        }
        return std::nullopt;
    };
    core::AppEntry entry{.id = text("id"),
                         .name = text("name"),
                         .icon = optional_text("icon"),
                         .wm_class = optional_text("wm_class"),
                         .actions = {}};
    for (const auto& action : value.get("actions").items()) {
        entry.actions.emplace_back(std::string(action.get("id").as_str().value_or("")),
                                   std::string(action.get("name").as_str().value_or("")));
    }
    return entry;
}

} // namespace

TestHost::TestHost(bridge::Bridge& bridge, core::FileWatcher& watcher,
                   std::span<const contract::EmbeddedFile> embedded)
    : bridge_(bridge), watcher_(watcher), embedded_(embedded) {
    fakes_.add("audio", std::make_unique<AudioFake>(bridge.services()));
    fakes_.add("battery", std::make_unique<BatteryFake>(bridge.services()));
    fakes_.add("bluetooth", std::make_unique<BluetoothFake>(bridge.services()));
    fakes_.add("brightness", std::make_unique<BrightnessFake>(bridge.services()));
    fakes_.add("compositor", std::make_unique<CompositorFake>(bridge.services()));
    fakes_.add("location", std::make_unique<LocationFake>(bridge.services()));
    fakes_.add("media", std::make_unique<MediaFake>(bridge.services(), bridge.scheduler()));
    fakes_.add("network", std::make_unique<NetworkFake>(bridge.services()));
    fakes_.add("power", std::make_unique<PowerFake>(bridge.services()));
    fakes_.add("sensors", std::make_unique<SensorsFake>(bridge.services()));
    fakes_.add("system", std::make_unique<SystemFake>(bridge.services()));
    fakes_.add("tray", std::make_unique<TrayFake>(bridge.services()));
}

TestHost::~TestHost() {
    styles_.reset();
    for (const auto& folder : folders_) {
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
    }
}

Value TestHost::temp_dir() {
    folders_.push_back(make_temp_dir());
    return {folders_.back().string()};
}

Value TestHost::write_file(std::string path, std::string text) {
    std::ofstream file(path, std::ios::binary);
    if (!(file << text)) {
        throw HostError::failed(std::format("can't write {}", path));
    }
    return {};
}

Value TestHost::remove_file(std::string path) {
    std::error_code error;
    std::filesystem::remove(path, error);
    if (error) {
        throw HostError::failed(error.message());
    }
    return {};
}

Value TestHost::read_text(std::string path) {
    const std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    std::ostringstream text;
    text << file.rdbuf();
    return {std::move(text).str()};
}

Value TestHost::test_window(std::uint32_t widget, std::optional<std::uint32_t> width,
                            std::optional<std::uint32_t> height) {
    return {static_cast<std::int64_t>(
        bridge_.add_widget(ui::make_test_window(bridge_.widget(widget), width, height)))};
}

Value TestHost::load_styles(std::string config_dir) {
    const auto display = Gdk::Display::get_default();
    if (!display) {
        throw HostError::failed("no display");
    }
    // The old sheets come off the display before the new ones go on.
    styles_.reset();
    style_errors_.clear();
    styles_ = std::make_unique<ui::Styles>(
        display, config_dir, embedded_, watcher_,
        [this](const std::vector<std::string>& errors) { style_errors_ = errors; });
    contract::ValueArray errors;
    for (const auto& error : style_errors_) {
        errors.emplace_back(error);
    }
    return Value::array(std::move(errors));
}

Value TestHost::minimum_width(std::uint32_t widget) {
    return {ui::minimum_width(bridge_.widget(widget))};
}

Value TestHost::keyboard_mode(std::uint32_t widget) {
    return ui::window_keyboard_mode(bridge_.widget(widget));
}

Value TestHost::fake_apps(const Value& apps) {
    std::vector<core::AppEntry> entries;
    for (const auto& app : apps.items()) {
        entries.push_back(app_entry(app));
    }
    bridge_.apps().fake(std::move(entries));
    return {};
}

Value TestHost::icon_shown(std::uint32_t image) {
    auto* const found = dynamic_cast<Gtk::Image*>(&bridge_.widget(image));
    return found != nullptr ? ui::icon_shown(*found) : Value();
}

Value TestHost::picture_shown(std::uint32_t picture) {
    auto* const found = dynamic_cast<Gtk::Picture*>(&bridge_.widget(picture));
    return found != nullptr ? ui::picture_shown(*found) : Value();
}

Value TestHost::icon_theme_has(std::string name) {
    return {ui::icon_theme_has(name)};
}

Value TestHost::fake_service(std::string name, const Value& snapshot, const Value& options) {
    return fakes_.fake_service(name, snapshot, options);
}

Value TestHost::service_requests(std::string name) {
    return fakes_.requests(name);
}

Value TestHost::service_following(std::string name) {
    return fakes_.following(name);
}

// Each of these arrives with the layer it tests: the services, HTTP and sockets, D-Bus.
Value TestHost::ipc_names() {
    contract::ValueArray names;
    for (auto& name : bridge_.ipc().names()) {
        names.emplace_back(std::move(name));
    }
    return Value::array(std::move(names));
}
Value TestHost::server_send(std::uint32_t server, std::string text) {
    socket_server(server).send(text);
    return {};
}
Value TestHost::server_drop(std::uint32_t server) {
    socket_server(server).drop_client();
    return {};
}
Value TestHost::http_server() {
    return http_.url();
}
Value TestHost::http_route(std::string path, const Value& route) {
    http_.route(path, route);
    return {};
}
Value TestHost::http_hits() {
    return http_.hits();
}
Value TestHost::ws_push(std::string text) {
    http_.push(text);
    return {};
}
Value TestHost::ws_close(std::uint32_t code) {
    http_.close_sockets(code);
    return {};
}
Value TestHost::dbus_own(bool owned) {
    bus_.own(owned);
    return {};
}
Value TestHost::dbus_count(std::uint32_t count) {
    bus_.count(count);
    return {};
}
Value TestHost::dbus_server(std::string name) {
    bus_.server(std::move(name));
    return {};
}
Value TestHost::dbus_object(std::string path, std::string xml) {
    bus_.object(path, xml);
    return {};
}
Value TestHost::dbus_reply(std::string path, std::string method, std::string text) {
    bus_.reply(path, method, text);
    return {};
}
Value TestHost::dbus_property(std::string path, std::string name, std::string text,
                              bool invalidate) {
    bus_.property(path, name, text, invalidate);
    return {};
}
Value TestHost::dbus_calls(std::string path) {
    return bus_.calls(path);
}

core::Task<Value> TestHost::ipc_call(std::string name, contract::ValueArray args,
                                     std::stop_token stop) {
    return answered(bridge_.ipc().call(bridge::IpcHandlers::Kind::Handler, std::move(name),
                                       std::move(args), std::move(stop)));
}
core::Task<Value> TestHost::ipc_run(std::string command, contract::ValueArray args,
                                    std::stop_token stop) {
    return answered(bridge_.ipc().call(bridge::IpcHandlers::Kind::Command, std::move(command),
                                       std::move(args), std::move(stop)));
}
core::Task<Value> TestHost::dbus_service(std::stop_token /*stop*/) {
    co_return bus_.start(bridge_.buses());
}
std::unique_ptr<contract::Resource> TestHost::serve(std::string path,
                                                    contract::bindings::EventEmitter events) {
    try {
        return SocketServer::listen(path, std::move(events));
    } catch (const Glib::Error& error) {
        throw HostError::failed(error.what());
    }
}

SocketServer& TestHost::socket_server(std::uint32_t id) {
    auto* const server = bridge_.handles().get_as<SocketServer>(id);
    if (server == nullptr) {
        throw HostError::invalid("no such server");
    }
    return *server;
}

} // namespace lunebar::app
