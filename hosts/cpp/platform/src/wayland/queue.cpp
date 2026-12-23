#include "lunebar/platform/wayland/queue.hpp"

#include "lunebar/core/log.hpp"

#include <cerrno>
#include <wayland-client-core.h>

namespace lunebar::platform::wayland {

namespace {

/// The GSource: `GSource` is first, so GLib's allocation of `struct_size` bytes is one of these.
struct QueueSource {
    GSource base;
    gpointer fd_tag;
    wl_display* display;
    wl_event_queue* queue;
};

// Whether events wait in the queue: preparing a read fails then. A prepared read is cancelled
// at once, which never waits.
bool has_events(wl_display* display, wl_event_queue* queue) {
    if (wl_display_prepare_read_queue(display, queue) == 0) {
        wl_display_cancel_read(display);
        return false;
    }
    return true;
}

// Dispatches what GDK already read, reads what's left on the socket, and dispatches that. False
// once the connection is lost.
bool read_and_dispatch(wl_display* display, wl_event_queue* queue) {
    if (wl_display_dispatch_queue_pending(display, queue) < 0) {
        return false;
    }
    if (wl_display_prepare_read_queue(display, queue) == 0 && wl_display_read_events(display) < 0 &&
        errno != EAGAIN) {
        return false;
    }
    return wl_display_dispatch_queue_pending(display, queue) >= 0;
}

gboolean prepare(GSource* source, gint* timeout) {
    *timeout = -1;
    const auto* const self = reinterpret_cast<QueueSource*>(source); // NOLINT
    return static_cast<gboolean>(has_events(self->display, self->queue));
}

gboolean check(GSource* source) {
    const auto* const self = reinterpret_cast<QueueSource*>(source); // NOLINT
    const auto ready = g_source_query_unix_fd(source, self->fd_tag) != 0;
    return static_cast<gboolean>(ready || has_events(self->display, self->queue));
}

gboolean dispatch(GSource* source, GSourceFunc /*callback*/, gpointer /*data*/) {
    const auto* const self = reinterpret_cast<QueueSource*>(source); // NOLINT
    if (read_and_dispatch(self->display, self->queue)) {
        wl_display_flush(self->display);
        return G_SOURCE_CONTINUE;
    }
    core::log_error("wayland", "connection lost: error {}", wl_display_get_error(self->display));
    return G_SOURCE_REMOVE;
}

// GLib takes it non-const but never writes through it.
GSourceFuncs source_funcs = {prepare, check, dispatch, nullptr, nullptr, nullptr};

} // namespace

Queue::Queue(wl_display* display)
    : display_(display), queue_(wl_display_create_queue(display)),
      wrapper_(static_cast<wl_display*>(wl_proxy_create_wrapper(display))) {
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapper_), queue_); // NOLINT
    source_ = g_source_new(&source_funcs, sizeof(QueueSource));
    auto* const self = reinterpret_cast<QueueSource*>(source_); // NOLINT
    self->display = display;
    self->queue = queue_;
    self->fd_tag = g_source_add_unix_fd(source_, wl_display_get_fd(display),
                                        static_cast<GIOCondition>(G_IO_IN | G_IO_HUP | G_IO_ERR));
    g_source_attach(source_, nullptr);
}

Queue::~Queue() {
    g_source_destroy(source_);
    g_source_unref(source_);
    wl_proxy_wrapper_destroy(wrapper_);
    wl_event_queue_destroy(queue_);
}

void Queue::flush() const {
    wl_display_flush(display_);
}

} // namespace lunebar::platform::wayland
