#include "lunebar/platform/gio_call.hpp"

#include <gio/gio.h>

#include <string>

namespace lunebar::platform {

core::Error error_from_glib(const Glib::Error& err) {
    const std::string message = err.what();
    if (err.matches(G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        return core::Error::cancelled(message);
    }
    if (err.matches(G_IO_ERROR, G_IO_ERROR_TIMED_OUT)) {
        return core::Error::timed_out(message);
    }
    // An unknown property or interface is only that one thing missing: the object is there.
    for (const auto code : {G_DBUS_ERROR_UNKNOWN_METHOD, G_DBUS_ERROR_UNKNOWN_OBJECT,
                            G_DBUS_ERROR_SERVICE_UNKNOWN, G_DBUS_ERROR_NAME_HAS_NO_OWNER}) {
        if (err.matches(G_DBUS_ERROR, code)) {
            return core::Error::missing(message);
        }
    }
    return core::Error::failed(message);
}

} // namespace lunebar::platform
