// A GLib source for an event queue on GDK's Wayland socket. GDK reads that socket too (on every
// main loop iteration, and in its own round trips), and a read moves events for every queue off
// the socket, so a plain fd watch can miss events already waiting in this queue. This source is
// also ready whenever the queue holds events.
//
// It never reads in `prepare` or `check`: GDK announces its read in its `prepare` and reads in its
// `check`, and libwayland makes a reader wait for every announced one, so a read between the two
// would block the main loop. In `dispatch`, every source has been checked and GDK's read is done.
use std::ffi::c_int;
use std::os::fd::RawFd;

use gtk::glib;
use gtk::glib::ffi;
use gtk::glib::translate::{FromGlibPtrFull, IntoGlib};

type Pending = Box<dyn Fn() -> bool>;
type Dispatch = Box<dyn FnMut() -> glib::ControlFlow>;

#[repr(C)]
struct Raw {
    // First, so a `*mut GSource` is a `*mut Raw` (GLib allocates `struct_size` bytes).
    source: ffi::GSource,
    fd_tag: ffi::gpointer,
    pending: Option<Pending>,
    dispatch: Option<Dispatch>,
}

static FUNCS: ffi::GSourceFuncs = ffi::GSourceFuncs {
    prepare: Some(prepare),
    check: Some(check),
    dispatch: Some(dispatch),
    finalize: Some(finalize),
    closure_callback: None,
    closure_marshal: None,
};

/// Attached to the default main context until dropped, or until `dispatch` breaks.
pub struct QueueSource(glib::Source);

impl QueueSource {
    /// `pending` says whether the queue already holds events, without reading; `dispatch` reads
    /// the socket and dispatches.
    #[expect(unsafe_code, reason = "a custom GSource; see SAFETY")]
    pub fn attach(
        fd: RawFd,
        pending: impl Fn() -> bool + 'static,
        dispatch: impl FnMut() -> glib::ControlFlow + 'static,
    ) -> Self {
        let size = u32::try_from(size_of::<Raw>()).unwrap_or(u32::MAX);
        let condition = glib::IOCondition::IN | glib::IOCondition::HUP | glib::IOCondition::ERR;
        // SAFETY: GLib never writes through the funcs pointer, so sharing the static is sound.
        // `g_source_new` returns a zeroed block of `size` bytes, a full reference owned here, with
        // the GSource first; the fields after it are written in place before GLib can call back,
        // and the zeroed `Option`s are `None` until then (null-pointer niche of `Box`).
        let source = unsafe {
            let raw = ffi::g_source_new(std::ptr::from_ref(&FUNCS).cast_mut(), size).cast::<Raw>();
            std::ptr::addr_of_mut!((*raw).pending).write(Some(Box::new(pending)));
            std::ptr::addr_of_mut!((*raw).dispatch).write(Some(Box::new(dispatch)));
            let tag = ffi::g_source_add_unix_fd(raw.cast(), fd, condition.into_glib());
            std::ptr::addr_of_mut!((*raw).fd_tag).write(tag);
            glib::Source::from_glib_full(raw.cast())
        };
        source.attach(None);
        Self(source)
    }
}

impl Drop for QueueSource {
    fn drop(&mut self) {
        if !self.0.is_destroyed() {
            self.0.destroy();
        }
    }
}

// SAFETY (for the callbacks below): GLib calls them with the source `attach` made, a `Raw`, on
// the main context's thread, one at a time, and `finalize` last.

#[expect(unsafe_code, reason = "GSource callback; see SAFETY above")]
unsafe extern "C" fn prepare(source: *mut ffi::GSource, timeout: *mut c_int) -> ffi::gboolean {
    // SAFETY: see above; GLib passes a valid `timeout`.
    unsafe {
        *timeout = -1;
        let raw = &*source.cast::<Raw>();
        raw.pending.as_ref().is_some_and(|pending| pending()).into_glib()
    }
}

#[expect(unsafe_code, reason = "GSource callback; see SAFETY above")]
unsafe extern "C" fn check(source: *mut ffi::GSource) -> ffi::gboolean {
    // SAFETY: see above; the tag is the one `g_source_add_unix_fd` returned for this source.
    unsafe {
        let raw = &*source.cast::<Raw>();
        let revents = ffi::g_source_query_unix_fd(source, raw.fd_tag);
        (revents != 0 || raw.pending.as_ref().is_some_and(|pending| pending())).into_glib()
    }
}

#[expect(unsafe_code, reason = "GSource callback; see SAFETY above")]
unsafe extern "C" fn dispatch(
    source: *mut ffi::GSource,
    _: ffi::GSourceFunc,
    _: ffi::gpointer,
) -> ffi::gboolean {
    // SAFETY: see above; GLib doesn't recurse into a source without G_SOURCE_CAN_RECURSE, so this
    // is the only reference to `dispatch` while it runs.
    let raw = unsafe { &mut *source.cast::<Raw>() };
    let flow = raw.dispatch.as_mut().map_or(glib::ControlFlow::Break, |dispatch| dispatch());
    flow.into_glib()
}

#[expect(unsafe_code, reason = "GSource callback; see SAFETY above")]
unsafe extern "C" fn finalize(source: *mut ffi::GSource) {
    // SAFETY: see above; nothing reads the closures after this, and GLib frees the block itself.
    let raw = unsafe { &mut *source.cast::<Raw>() };
    raw.pending.take();
    raw.dispatch.take();
}
