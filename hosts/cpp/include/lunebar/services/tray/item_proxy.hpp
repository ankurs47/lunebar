#pragma once

// One StatusNotifierItem followed by the host: its properties read whole, again after any signal it
// sends (apps send `NewIcon`, `NewStatus`, ... rather than `PropertiesChanged`, and GIO's property
// cache would miss them), at most once per `kSettle` since some animate their icon. It follows its
// bus name's owner itself, since not every watcher reports an item going.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/platform/dbus/signals.hpp"
#include "lunebar/services/tray/registry.hpp"
#include "lunebar/services/tray/snapshot.hpp"

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::services::tray {

/// How long changes are gathered before the properties are read again.
inline constexpr std::chrono::milliseconds kSettle{100};
/// How long a bus name may be without an owner before its item goes: some apps flicker.
inline constexpr std::chrono::milliseconds kGrace{500};

/// What items need from the host.
struct ItemEnvironment {
    core::Scheduler& scheduler;
    core::ThreadPool& pool;
    platform::dbus::Connection connection;
    /// Where icons written from pixels go.
    std::filesystem::path folder;
    /// Whether the icon theme has the name; false without a display.
    std::function<bool(const std::string& name)> in_theme;
};

/// What the item tells the host: a change, or that it is gone. `gone` may drop the item, so it is
/// told from the loop, never from the item's own tasks or timers.
struct ItemHooks {
    std::function<void()> changed;
    std::function<void(const std::string& id)> gone;
};

/// Where an item's own methods are, for calls that outlive the lookup.
struct ItemTarget {
    platform::dbus::Connection connection;
    std::string name;
    std::string path;
    std::string iface;
};

class ItemProxy {
public:
    /// None for an id that is no bus name and path.
    [[nodiscard]] static std::unique_ptr<ItemProxy>
    make(std::shared_ptr<const ItemEnvironment> environment, std::string id, ItemHooks hooks);
    ~ItemProxy();

    ItemProxy(const ItemProxy&) = delete;
    ItemProxy& operator=(const ItemProxy&) = delete;
    ItemProxy(ItemProxy&&) = delete;
    ItemProxy& operator=(ItemProxy&&) = delete;

    [[nodiscard]] const std::string& id() const noexcept { return id_; }
    [[nodiscard]] const Address& address() const noexcept { return address_; }
    /// The item, once its properties have been read.
    [[nodiscard]] const std::optional<Item>& item() const noexcept { return item_; }
    /// The unique name behind the bus name, once known.
    [[nodiscard]] const std::optional<std::string>& owner() const noexcept { return owner_; }
    [[nodiscard]] std::optional<std::string> menu_path() const;
    [[nodiscard]] ItemTarget target() const;

    /// Reads the properties again.
    void read();

private:
    ItemProxy(std::shared_ptr<const ItemEnvironment> environment, std::string id, Address address,
              ItemHooks hooks);
    void follow();
    void changed();
    void gone() const;
    void owner_appeared(std::string_view owner);
    void owner_vanished();
    static core::Task<void> read_task(std::stop_token stop, ItemProxy* self);

    std::shared_ptr<const ItemEnvironment> environment_;
    std::string id_;
    Address address_;
    ItemHooks hooks_;
    std::optional<std::string_view> iface_;
    platform::dbus::Properties properties_;
    std::optional<Item> item_;
    std::optional<std::string> owner_;
    bool settling_ = false;
    bool graced_ = false;
    core::ScopedTimer refresh_;
    core::ScopedTimer grace_;
    /// The read in flight; the next read, or the item's going, abandons it.
    std::unique_ptr<core::TaskScope> reading_ = std::make_unique<core::TaskScope>();
    platform::dbus::SignalSubscription signals_;
    platform::dbus::NameWatch watch_;
};

/// Calls one of the item's own methods.
[[nodiscard]] core::Task<void> call_item(core::Scheduler& scheduler, ItemTarget target,
                                         std::string method, Glib::VariantContainerBase parameters,
                                         std::stop_token stop);

/// Calls one of the item's own methods; false when it hasn't that method.
[[nodiscard]] core::Task<bool> call_item_if_known(core::Scheduler& scheduler, ItemTarget target,
                                                  std::string method,
                                                  Glib::VariantContainerBase parameters,
                                                  std::stop_token stop);

} // namespace lunebar::services::tray
