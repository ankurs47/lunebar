#pragma once

// The StatusNotifierWatcher, run when nobody else runs one (`docs/design/services.md`, `svc.tray`):
// apps register their items with it and hosts read them from it. It asks for the name and waits in
// line while another watcher has it, so it takes over when that one goes; apps watch the name and
// register again with whoever owns it. An item goes when its bus name loses its owner.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/exported.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/services/tray/registry.hpp"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::tray {

inline constexpr std::string_view kWatcherName = "org.kde.StatusNotifierWatcher";
inline constexpr std::string_view kWatcherPath = "/StatusNotifierWatcher";

class Watcher {
public:
    /// Exports the watcher on `connection` and asks for its name.
    Watcher(core::Scheduler& scheduler, platform::dbus::Connection connection);
    ~Watcher();

    Watcher(const Watcher&) = delete;
    Watcher& operator=(const Watcher&) = delete;
    Watcher(Watcher&&) = delete;
    Watcher& operator=(Watcher&&) = delete;

    /// The ids of the items registered, in order.
    [[nodiscard]] std::vector<std::string> items() const { return registry_.ids(); }

    /// Whether the name is ours (another watcher has it otherwise), for tests.
    [[nodiscard]] bool owns_name() const noexcept { return owns_name_; }

private:
    void called(std::string_view sender, std::string_view method,
                const Glib::VariantContainerBase& parameters,
                const platform::dbus::ExportedObject::Invocation& invocation);
    [[nodiscard]] Glib::VariantBase property(std::string_view name) const;
    void register_item(std::string_view sender, std::string_view arg);
    void register_host(std::string_view sender);
    void watch(const std::string& name);
    void vanished(const std::string& name);
    void forget_all();
    void emit(const std::string& signal, const Glib::VariantContainerBase& parameters) const;

    core::Scheduler& scheduler_;
    platform::dbus::Connection connection_;
    Registry registry_;
    /// Host bus names.
    std::vector<std::string> hosts_;
    /// A watch per bus name an item or host lives on.
    std::map<std::string, platform::dbus::NameWatch> watches_;
    bool owns_name_ = false;
    std::optional<platform::dbus::NameOwner> owner_;
    std::unique_ptr<platform::dbus::ExportedObject> object_;
    /// Posted work finds this gone with the watcher.
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace lunebar::services::tray
