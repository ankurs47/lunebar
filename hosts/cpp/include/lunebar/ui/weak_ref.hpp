#pragma once

#include <glib-object.h>
#include <glibmm/refptr.h>
#include <glibmm/wrap.h>

namespace lunebar::ui {

/// A weak reference to a gtkmm object: it does not keep the object alive, and says when it is gone.
/// gtkmm has none, so this is GLib's `GWeakRef`. The main thread only: `lock` and `expired` both
/// take a strong reference, and dropping the last one (or wrapping the object, as `lock` does)
/// off the main thread is unsafe for a GTK widget. Holding or passing a `WeakRef` to another
/// thread is fine, as long as it is read back on the main thread.
template <typename Wrapper> class WeakRef {
public:
    explicit WeakRef(Wrapper& object) { g_weak_ref_init(&ref_, object.gobj()); }
    ~WeakRef() { g_weak_ref_clear(&ref_); }
    WeakRef(const WeakRef&) = delete;
    WeakRef& operator=(const WeakRef&) = delete;

    /// The object, held for the caller, or null once it is gone.
    [[nodiscard]] Glib::RefPtr<Wrapper> lock() const {
        auto* const held = static_cast<GObject*>(g_weak_ref_get(&ref_));
        if (held == nullptr) {
            return nullptr;
        }
        auto* const wrapper = dynamic_cast<Wrapper*>(Glib::wrap_auto(held));
        if (wrapper == nullptr) {
            g_object_unref(held); // not a `Wrapper`: give back the reference `g_weak_ref_get` took
            return nullptr;
        }
        // That reference is the one the `RefPtr` owns.
        return Glib::make_refptr_for_instance(wrapper);
    }

    /// Whether the object is gone. It makes no wrapper, so it is fit for a test of what freed it.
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

} // namespace lunebar::ui
