#pragma once

#include <glib-object.h>
#include <glibmm/refptr.h>
#include <glibmm/wrap.h>

namespace lunebar::ui {

/// A weak reference to a gtkmm object: it does not keep the object alive, and says when it is gone.
/// gtkmm has none, so this is GLib's `GWeakRef`. One is safe to read from another thread than the
/// object's owner, though a `RefPtr` made by `lock` is the main thread's to use.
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
        // The reference `g_weak_ref_get` took is the one the `RefPtr` owns.
        return Glib::make_refptr_for_instance(dynamic_cast<Wrapper*>(Glib::wrap_auto(held)));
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
