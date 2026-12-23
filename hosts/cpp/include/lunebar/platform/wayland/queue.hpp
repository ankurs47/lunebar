#pragma once

#include <glib.h>

#include <wayland-client-core.h>

namespace lunebar::platform::wayland {

/// An event queue on a Wayland connection, run from GLib's main loop. Every object a backend
/// binds on `proxy_display()` is dispatched by this queue, in a main loop iteration, not nested.
///
/// The connection is GDK's: GDK reads its socket too (on every main loop iteration, and in its own
/// round trips), and a read moves events for every queue off the socket, so a plain fd watch can
/// miss events already waiting in this queue. The source is also ready whenever the queue holds
/// events, and it never reads in `prepare` or `check`: GDK announces its read in its `prepare`
/// and reads in its `check`, and libwayland makes a reader wait for every announced one, so a read
/// between the two would block the main loop. In `dispatch` every source has been checked and
/// GDK's read is done.
class Queue {
public:
    /// A queue on `display`, which must outlive it.
    explicit Queue(wl_display* display);
    ~Queue();

    Queue(const Queue&) = delete;
    Queue& operator=(const Queue&) = delete;

    /// The display as seen through this queue: new objects made from it are dispatched here.
    [[nodiscard]] wl_display* proxy_display() const noexcept { return wrapper_; }
    /// Sends the requests made so far.
    void flush() const;

private:
    wl_display* display_;
    wl_event_queue* queue_;
    wl_display* wrapper_;
    GSource* source_;
};

} // namespace lunebar::platform::wayland
