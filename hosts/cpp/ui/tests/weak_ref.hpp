#pragma once

#include <glib-object.h>

// A weak reference to a GObject, to check that something freed it. gtkmm has no weak reference, so
// this is the C one.
class WeakRef {
public:
    explicit WeakRef(gpointer object) { g_weak_ref_init(&ref_, object); }
    ~WeakRef() { g_weak_ref_clear(&ref_); }
    WeakRef(const WeakRef&) = delete;
    WeakRef& operator=(const WeakRef&) = delete;

    /// Whether the object is gone.
    [[nodiscard]] bool expired() const {
        gpointer left = g_weak_ref_get(&ref_);
        if (left == nullptr) {
            return true;
        }
        g_object_unref(left);
        return false;
    }

private:
    // `g_weak_ref_get` takes a non-const reference; looking does not change what is held.
    mutable GWeakRef ref_;
};
