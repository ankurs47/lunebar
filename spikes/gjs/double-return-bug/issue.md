**Title:** Floating-point return values of vfuncs implemented in JS reach C as garbage (truncated integer bits)

### Summary

When a vfunc (interface or class virtual function) whose return type is `gdouble` or `gfloat` is implemented in JS, C callers get garbage. The value is converted to an integer, and the bits of that integer are then read as a double: `1.5` arrives as `5e-324` (the bits of the integer `1`).

### Steps to reproduce

```js
import GObject from 'gi://GObject';
import Gdk from 'gi://Gdk?version=4.0';

const MyPaintable = GObject.registerClass({
    Implements: [Gdk.Paintable],
}, class MyPaintable extends GObject.Object {
    vfunc_get_intrinsic_aspect_ratio() {
        return 1.5;
    }
});

// Calls the C wrapper gdk_paintable_get_intrinsic_aspect_ratio(), which calls the JS vfunc above
print(new MyPaintable().get_intrinsic_aspect_ratio());
```

Run with `gjs -m repro.js`.

**Expected:** `1.5`
**Actual:** `5e-324`

Returning `2.25` gives `1e-323` (the bits of `2`), and `73` gives `3.6e-322` (the bits of `73`). The same happens with a double-returning interface method or interface property getter defined in a Vala library and implemented in JS. `int` and `gboolean` returns are correct.

### Cause

In `gi/function.cpp`, `set_ffi_arg()` handles floating-point types in the same branch as unsigned integers and stores them through an `ffi_arg*`:

```cpp
} else if constexpr (std::is_floating_point_v<T> || std::is_unsigned_v<T>) {
    *static_cast<ffi_arg*>(result) = gjs_arg_get<TAG>(value);
```

`ffi_arg` is an unsigned integer type, so the assignment converts the double to an integer. libffi then returns the contents of the result buffer as a `double`. libffi's documentation says the `ffi_arg`-sized return slot is for integral types narrower than a word; floating-point results must be stored as their own type.

The same code is present in 1.66.0, 1.70.0, 1.76.0, 1.80.2, 1.84.2, 1.86.0, 1.88.0, 1.90.2 and current `master`. !779 rewrote `set_ffi_arg()` into its current form but kept the floating-point branch unchanged.

### Suggested fix

```diff
 template <typename TAG>
 static inline void set_ffi_arg(void* result, GIArgument* value) {
     using T = Gjs::Tag::RealT<TAG>;
     if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) {
         *static_cast<ffi_sarg*>(result) = gjs_arg_get<TAG>(value);
-    } else if constexpr (std::is_floating_point_v<T> || std::is_unsigned_v<T>) {
+    } else if constexpr (std::is_floating_point_v<T>) {
+        *static_cast<T*>(result) = gjs_arg_get<TAG>(value);
+    } else if constexpr (std::is_unsigned_v<T>) {
         *static_cast<ffi_arg*>(result) = gjs_arg_get<TAG>(value);
     } else if constexpr (std::is_pointer_v<T>) {
```

A regression test could implement `Gdk.Paintable.vfunc_get_intrinsic_aspect_ratio` in the GTK 4 tests, or add `gdouble`/`gfloat`-returning vfuncs to the marshalling tests.

### Workarounds

Return the value through an out parameter instead, or have C read it as a GObject property (`g_object_get()`). Both give the correct value.

### Environment

- GJS 1.90.2 (Fedora 45, `gjs-1.90.2-1.fc45.x86_64`)
- libffi 3.5.2, mozjs 140.17.0
- x86_64
