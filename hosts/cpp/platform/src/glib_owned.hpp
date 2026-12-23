#pragma once

#include <glib-object.h>

#include <memory>

namespace lunebar::platform {

/// A GObject reference that its owner drops. For the objects of a C API that gtkmm has no wrapper
/// for (libsoup).
template <typename T> struct Unref {
    void operator()(T* object) const noexcept { g_object_unref(object); }
};
template <typename T> using Owned = std::unique_ptr<T, Unref<T>>;

struct FreeError {
    void operator()(GError* error) const noexcept { g_error_free(error); }
};

/// GLib's `GError**` out parameter, as `f(..., std::out_ptr(error))`: set when the call failed,
/// freed with the pointer.
using OwnedError = std::unique_ptr<GError, FreeError>;

} // namespace lunebar::platform
