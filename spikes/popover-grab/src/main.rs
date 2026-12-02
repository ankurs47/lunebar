//! Spike for issue #5: does a GtkPopover (xdg_popup with a grab) work as a dropdown from a
//! gtk4-layer-shell bar? Opens one bar per output with three menu buttons (left, centre, right
//! edge). Each popover holds an entry, a slider and a long list, and is larger than the bar.
//! Everything observable is logged to stderr with a millisecond timestamp.
//!
//! Options (env vars, so the bench scripts can pass them through):
//!   SPIKE_KB      none | on-demand | exclusive | dynamic | release   (bar's keyboard
//!                 interactivity, default none; dynamic = none, on-demand while a popover is open;
//!                 release = on-demand, dropping to none briefly when a popover closes)
//!   SPIKE_OPEN_KB on-demand | exclusive   (mode used while open with dynamic, default on-demand)
//!   SPIKE_EDGE    top | bottom                   (default top)
//!   SPIKE_ANIM    1 to add a CSS open animation to the popover contents

use std::time::Instant;

use gtk4::prelude::*;
use gtk4::{gdk, glib};
use gtk4_layer_shell::{Edge, KeyboardMode, Layer, LayerShell};

thread_local! {
    static START: Instant = Instant::now();
}

macro_rules! log {
    ($($arg:tt)*) => {{
        let ms = START.with(|s| s.elapsed().as_millis());
        eprintln!("[{ms:>7}] {}", format!($($arg)*));
    }};
}

const CSS: &str = "
window.bar { background: #222; }
window.bar button { color: #eee; padding: 2px 12px; }
popover.spike > contents { padding: 12px; }
";

const ANIM_CSS: &str = "
@keyframes spike-open { from { opacity: 0; } to { opacity: 1; } }
popover.spike > contents { animation: spike-open 150ms ease-out; }
";

fn main() -> glib::ExitCode {
    START.with(|_| ());
    let app = gtk4::Application::builder()
        .application_id("dev.lunebar.spike.popover")
        .build();
    app.connect_activate(activate);
    app.run_with_args::<&str>(&[])
}

fn keyboard_mode() -> KeyboardMode {
    match std::env::var("SPIKE_KB").as_deref() {
        Ok("on-demand" | "release") => KeyboardMode::OnDemand,
        Ok("exclusive") => KeyboardMode::Exclusive,
        _ => KeyboardMode::None,
    }
}

fn dynamic_kb() -> bool {
    std::env::var("SPIKE_KB").as_deref() == Ok("dynamic")
}

fn activate(app: &gtk4::Application) {
    let provider = gtk4::CssProvider::new();
    let mut css = CSS.to_owned();
    if std::env::var("SPIKE_ANIM").as_deref() == Ok("1") {
        css.push_str(ANIM_CSS);
    }
    provider.load_from_string(&css);
    let Some(display) = gdk::Display::default() else {
        log!("no display");
        return;
    };
    gtk4::style_context_add_provider_for_display(
        &display,
        &provider,
        gtk4::STYLE_PROVIDER_PRIORITY_APPLICATION,
    );

    let monitors = display.monitors();
    for i in 0..monitors.n_items() {
        if let Some(mon) = monitors.item(i).and_downcast::<gdk::Monitor>() {
            make_bar(app, &mon);
        }
    }
}

fn make_bar(app: &gtk4::Application, mon: &gdk::Monitor) {
    let name = mon.connector().map(|c| c.to_string()).unwrap_or_default();
    let geo = mon.geometry();
    let kb = keyboard_mode();
    let bottom = std::env::var("SPIKE_EDGE").as_deref() == Ok("bottom");
    log!(
        "bar on {name}: {}x{}+{}+{} kb={kb:?} edge={}",
        geo.width(),
        geo.height(),
        geo.x(),
        geo.y(),
        if bottom { "bottom" } else { "top" }
    );

    let win = gtk4::ApplicationWindow::new(app);
    win.add_css_class("bar");
    win.init_layer_shell();
    win.set_namespace(Some("lunebar-spike"));
    win.set_layer(Layer::Top);
    win.set_monitor(Some(mon));
    win.set_anchor(if bottom { Edge::Bottom } else { Edge::Top }, true);
    win.set_anchor(Edge::Left, true);
    win.set_anchor(Edge::Right, true);
    win.auto_exclusive_zone_enable();
    win.set_keyboard_mode(kb);
    win.set_default_size(-1, 30);

    let bar = gtk4::CenterBox::new();
    bar.set_start_widget(Some(&menu_button(&win, &name, "left")));
    bar.set_center_widget(Some(&menu_button(&win, &name, "centre")));
    bar.set_end_widget(Some(&menu_button(&win, &name, "right")));
    win.set_child(Some(&bar));

    let n = name.clone();
    win.connect_is_active_notify(move |w| log!("{n}: bar is-active={}", w.is_active()));
    win.present();
}

fn menu_button(win: &gtk4::ApplicationWindow, output: &str, pos: &str) -> gtk4::MenuButton {
    let tag = format!("{output}/{pos}");
    let btn = gtk4::MenuButton::builder().label(pos).build();
    let press = gtk4::GestureClick::new();
    press.set_propagation_phase(gtk4::PropagationPhase::Capture);
    let t = tag.clone();
    press.connect_pressed(move |_, n, x, y| log!("{t}: button press n={n} at {x:.0},{y:.0}"));
    btn.add_controller(press);
    let motion = gtk4::EventControllerMotion::new();
    let t = tag.clone();
    motion.connect_enter(move |_, _, _| log!("{t}: pointer enter"));
    let t = tag.clone();
    motion.connect_leave(move |_| log!("{t}: pointer leave"));
    btn.add_controller(motion);
    let pop = gtk4::Popover::new();
    pop.add_css_class("spike");
    pop.set_autohide(true);
    pop.set_has_arrow(false);

    let col = gtk4::Box::new(gtk4::Orientation::Vertical, 8);
    col.set_size_request(420, 500);

    let entry = gtk4::Entry::builder().placeholder_text("filter…").build();
    let t = tag.clone();
    entry.connect_changed(move |e| log!("{t}: entry text={:?}", e.text()));
    let keys = gtk4::EventControllerKey::new();
    keys.set_propagation_phase(gtk4::PropagationPhase::Capture);
    let t = tag.clone();
    keys.connect_key_pressed(move |_, key, _, _| {
        log!("{t}: key {:?}", key.name());
        glib::Propagation::Proceed
    });
    entry.add_controller(keys);
    let t = tag.clone();
    entry.connect_has_focus_notify(move |e| log!("{t}: entry has-focus={}", e.has_focus()));

    let scale = gtk4::Scale::with_range(gtk4::Orientation::Horizontal, 0.0, 100.0, 1.0);
    scale.set_value(50.0);
    let t = tag.clone();
    scale.connect_value_changed(move |s| log!("{t}: slider={}", s.value()));

    let list = gtk4::ListBox::new();
    for i in 0..40 {
        list.append(&gtk4::Label::new(Some(&format!("row {i}"))));
    }
    let t = tag.clone();
    list.connect_row_activated(move |_, r| log!("{t}: row {} activated", r.index()));
    let scroller = gtk4::ScrolledWindow::builder()
        .child(&list)
        .vexpand(true)
        .build();

    col.append(&entry);
    col.append(&scale);
    col.append(&scroller);
    pop.set_child(Some(&col));

    // SPIKE_KB=dynamic: the bar stays at `none` and asks for on-demand only while a popover is
    // open, so the popup can take keys and focus goes back to the app when it closes.
    if dynamic_kb() {
        let w = win.clone();
        let open_mode = match std::env::var("SPIKE_OPEN_KB").as_deref() {
            Ok("exclusive") => KeyboardMode::Exclusive,
            _ => KeyboardMode::OnDemand,
        };
        pop.connect_show(move |_| w.set_keyboard_mode(open_mode));
        let w = win.clone();
        pop.connect_closed(move |_| w.set_keyboard_mode(KeyboardMode::None));
    }

    // SPIKE_KB=release: the bar stays at on-demand, but drops to none for a moment when a popover
    // closes so the compositor hands keyboard focus back to the app.
    if std::env::var("SPIKE_KB").as_deref() == Ok("release") {
        let w = win.clone();
        pop.connect_closed(move |_| {
            w.set_keyboard_mode(KeyboardMode::None);
            let w = w.clone();
            glib::timeout_add_local_once(std::time::Duration::from_millis(100), move || {
                w.set_keyboard_mode(KeyboardMode::OnDemand)
            });
        });
    }

    let t = tag.clone();
    pop.connect_show(move |p| {
        log!("{t}: popover show");
        let p = p.clone();
        let t = t.clone();
        // The popup surface is positioned by the compositor; read it back once laid out.
        glib::timeout_add_local_once(std::time::Duration::from_millis(300), move || {
            log_popup_geometry(&t, &p);
        });
    });
    let t = tag.clone();
    pop.connect_closed(move |_| log!("{t}: popover closed"));

    btn.set_popover(Some(&pop));
    btn
}

fn log_popup_geometry(tag: &str, pop: &gtk4::Popover) {
    let Some(surface) = pop.native().and_then(|n| n.surface()) else {
        log!("{tag}: popover has no surface");
        return;
    };
    let Some(popup) = surface.downcast_ref::<gdk::Popup>() else {
        log!("{tag}: popover surface is not a GdkPopup");
        return;
    };
    let parent = popup
        .parent()
        .map(|p| (p.width(), p.height()))
        .unwrap_or_default();
    log!(
        "{tag}: popup at {},{} size {}x{} (parent {}x{}) mapped={}",
        popup.position_x(),
        popup.position_y(),
        surface.width(),
        surface.height(),
        parent.0,
        parent.1,
        surface.is_mapped()
    );
}
