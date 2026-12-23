#pragma once

#include "lunebar/platform/dbus/bus.hpp"

#include <giomm/dbusinterfacevtable.h>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::fakes {

/// A D-Bus object scripted by a test, for daemons whose interfaces Lunebar talks to (mako, dunst):
/// registered from introspection XML, it answers each method with the value the test set, holds
/// the properties the test set and announces them, and records every call. Values are GVariant
/// text with its types (`([{'id': <uint32 1>}],)`), so a reply has the daemon's exact types.
class FakeObject {
public:
    /// The first interface of `xml` at `path`. Throws `Glib::Error` for XML GLib refuses.
    FakeObject(platform::dbus::Connection connection, std::string path, std::string_view xml);
    ~FakeObject();

    FakeObject(const FakeObject&) = delete;
    FakeObject& operator=(const FakeObject&) = delete;

    /// What `method` answers from now on: the text of its out arguments' tuple. Throws
    /// `Glib::Error` for text GLib cannot parse.
    void reply(const std::string& method, const std::string& text);
    /// What `method` answers from now on: the remote error `name` with `message`.
    void reply_error(const std::string& method, const std::string& name,
                     const std::string& message);
    /// Leaves each call to `method` unanswered until `release`.
    void hold(const std::string& method);
    /// Answers the held calls to `method` as it would be answered unheld, and stops holding it.
    void release(const std::string& method);
    /// Emits `signal` from the object; `text` is the tuple of its arguments. Throws `Glib::Error`
    /// for text GLib cannot parse.
    void emit_signal(const std::string& signal, const std::string& text);
    /// Sets a property and announces it: with its value, or (`invalidate`) by name only.
    void set_property(const std::string& name, const std::string& text, bool invalidate);
    /// Each call so far, as `Method (args)` or `set Name value`.
    [[nodiscard]] std::vector<std::string> calls() const;

private:
    struct Script;

    platform::dbus::Connection connection_;
    std::string path_;
    std::string iface_;
    std::shared_ptr<Script> script_;
    std::unique_ptr<Gio::DBus::InterfaceVTable> vtable_;
    unsigned registration_ = 0;
};

} // namespace lunebar::fakes
