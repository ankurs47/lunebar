#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"
#include "lunebar/ui/styles.hpp"

#include "fake_bus.hpp"
#include "fake_http.hpp"
#include "service_fakes.hpp"
#include "socket_server.hpp"

#include <filesystem>
#include <memory>
#include <vector>

namespace lunebar::app {

/// The host functions only JS tests have (`lunebar --test`): files in a temp folder and the GTK
/// helpers that look at what widgets did. Never installed for a config. What a test needs from the
/// services, D-Bus, HTTP and IPC is added with those layers; until then a test that calls it
/// fails, and the differential run of `tests/js` counts it.
class TestHost final : public contract::bindings::testing::Handlers {
public:
    TestHost(bridge::Bridge& bridge, core::FileWatcher& watcher,
             std::span<const contract::EmbeddedFile> embedded);
    ~TestHost() override;

    contract::Value temp_dir() override;
    contract::Value write_file(std::string path, std::string text) override;
    contract::Value remove_file(std::string path) override;
    contract::Value read_text(std::string path) override;
    contract::Value ipc_names() override;
    contract::Value test_window(std::uint32_t widget, std::optional<std::uint32_t> width,
                                std::optional<std::uint32_t> height) override;
    contract::Value load_styles(std::string config_dir) override;
    contract::Value minimum_width(std::uint32_t widget) override;
    contract::Value keyboard_mode(std::uint32_t widget) override;
    contract::Value fake_apps(const contract::Value& apps) override;
    contract::Value icon_shown(std::uint32_t image) override;
    contract::Value picture_shown(std::uint32_t picture) override;
    contract::Value icon_theme_has(std::string name) override;
    contract::Value server_send(std::uint32_t server, std::string text) override;
    contract::Value server_drop(std::uint32_t server) override;
    contract::Value fake_service(std::string name, const contract::Value& snapshot,
                                 const contract::Value& options) override;
    contract::Value service_requests(std::string name) override;
    contract::Value service_following(std::string name) override;
    contract::Value http_server() override;
    contract::Value http_route(std::string path, const contract::Value& route) override;
    contract::Value http_hits() override;
    contract::Value ws_push(std::string text) override;
    contract::Value ws_close(std::uint32_t code) override;
    contract::Value dbus_own(bool owned) override;
    contract::Value dbus_count(std::uint32_t count) override;
    contract::Value dbus_server(std::string name) override;
    contract::Value dbus_object(std::string path, std::string xml) override;
    contract::Value dbus_reply(std::string path, std::string method, std::string text) override;
    contract::Value dbus_property(std::string path, std::string name, std::string text,
                                  bool invalidate) override;
    contract::Value dbus_calls(std::string path) override;
    core::Task<contract::Value> ipc_call(std::string name, contract::ValueArray args,
                                         std::stop_token stop) override;
    core::Task<contract::Value> ipc_run(std::string command, contract::ValueArray args,
                                        std::stop_token stop) override;
    core::Task<contract::Value> dbus_service(std::stop_token stop) override;
    std::unique_ptr<contract::Resource> serve(std::string path,
                                              contract::bindings::EventEmitter events) override;

private:
    SocketServer& socket_server(std::uint32_t id);

    bridge::Bridge& bridge_;
    core::FileWatcher& watcher_;
    std::span<const contract::EmbeddedFile> embedded_;
    /// Removed with the runtime, as the test's own.
    std::vector<std::filesystem::path> folders_;
    ServiceFakes fakes_;
    FakeBus bus_;
    FakeHttp http_;
    std::unique_ptr<ui::Styles> styles_;
    std::vector<std::string> style_errors_;
};

} // namespace lunebar::app
