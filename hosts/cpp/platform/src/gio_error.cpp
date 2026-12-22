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
    return core::Error::failed(message);
}

} // namespace lunebar::platform
