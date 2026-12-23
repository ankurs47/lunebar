#include "test_host.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/test_support.hpp"

#include "system_fake.hpp"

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

// The part of the test host that belongs to a layer of the C++ host that is not there yet.
HostError unsupported(std::string_view function) {
    return HostError::failed(std::format("{} is not in the C++ host yet", function));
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
    fakes_.add("system", std::make_unique<SystemFake>(bridge.services()));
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

// Each of these arrives with the layer it tests: IPC, the services, HTTP and sockets, D-Bus.
Value TestHost::ipc_names() {
    throw unsupported("ipc_names");
}
Value TestHost::server_send(std::uint32_t /*server*/, std::string /*text*/) {
    throw unsupported("server_send");
}
Value TestHost::server_drop(std::uint32_t /*server*/) {
    throw unsupported("server_drop");
}
Value TestHost::http_server() {
    throw unsupported("http_server");
}
Value TestHost::http_route(std::string /*path*/, const Value& /*route*/) {
    throw unsupported("http_route");
}
Value TestHost::http_hits() {
    throw unsupported("http_hits");
}
Value TestHost::ws_push(std::string /*text*/) {
    throw unsupported("ws_push");
}
Value TestHost::ws_close(std::uint32_t /*code*/) {
    throw unsupported("ws_close");
}
Value TestHost::dbus_own(bool /*owned*/) {
    throw unsupported("dbus_own");
}
Value TestHost::dbus_count(std::uint32_t /*count*/) {
    throw unsupported("dbus_count");
}
Value TestHost::dbus_server(std::string /*name*/) {
    throw unsupported("dbus_server");
}
Value TestHost::dbus_object(std::string /*path*/, std::string /*xml*/) {
    throw unsupported("dbus_object");
}
Value TestHost::dbus_reply(std::string /*path*/, std::string /*method*/, std::string /*text*/) {
    throw unsupported("dbus_reply");
}
Value TestHost::dbus_property(std::string /*path*/, std::string /*name*/, std::string /*text*/,
                              bool /*invalidate*/) {
    throw unsupported("dbus_property");
}
Value TestHost::dbus_calls(std::string /*path*/) {
    throw unsupported("dbus_calls");
}

core::Task<Value> TestHost::ipc_call(std::string /*name*/, contract::ValueArray /*args*/,
                                     std::stop_token /*stop*/) {
    throw unsupported("ipc_call");
    co_return Value();
}
core::Task<Value> TestHost::ipc_run(std::string /*command*/, contract::ValueArray /*args*/,
                                    std::stop_token /*stop*/) {
    throw unsupported("ipc_run");
    co_return Value();
}
core::Task<Value> TestHost::dbus_service(std::stop_token /*stop*/) {
    throw unsupported("dbus_service");
    co_return Value();
}
std::unique_ptr<contract::Resource> TestHost::serve(std::string /*path*/,
                                                    contract::bindings::EventEmitter /*events*/) {
    throw unsupported("serve");
}

} // namespace lunebar::app
