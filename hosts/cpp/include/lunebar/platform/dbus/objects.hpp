#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/variant.hpp"

#include <giomm/dbusobjectmanagerclient.h>
#include <sigc++/connection.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lunebar::platform::dbus {

/// An `ObjectManager` as a tree of JSON: object path, interface, properties. It tells the whole
/// tree when it changes, once for a burst of changes, and nothing after it is dropped.
class Objects {
public:
    using OnTree = std::function<void(const Json& tree)>;

    /// "no answer from <name>" after ten seconds.
    [[nodiscard]] static core::Task<std::unique_ptr<Objects>>
    open(core::Scheduler& scheduler, Connection connection, std::string name, std::string path,
         OnTree on_tree, std::stop_token stop);

    ~Objects();

    Objects(const Objects&) = delete;
    Objects& operator=(const Objects&) = delete;
    Objects(Objects&&) = delete;
    Objects& operator=(Objects&&) = delete;

    [[nodiscard]] Json tree() const;

    [[nodiscard]] const Glib::RefPtr<Gio::DBus::ObjectManagerClient>& client() const noexcept {
        return client_;
    }

private:
    struct Changes;

    Objects(core::Scheduler& scheduler, Glib::RefPtr<Gio::DBus::ObjectManagerClient> client,
            OnTree on_tree);

    Glib::RefPtr<Gio::DBus::ObjectManagerClient> client_;
    std::shared_ptr<Changes> changes_;
    std::vector<sigc::connection> connections_;
};

} // namespace lunebar::platform::dbus
