//! One-clock bar, the GTK4 counterpart of `tools/bench/qsmin`: a 32 px gtk4-layer-shell bar on
//! every output with a centred label updated each second. Nothing else, so its memory is the floor
//! a GTK4 bar starts from.

use std::time::Duration;

use gtk4::prelude::*;
use gtk4::{gdk, glib};
use gtk4_layer_shell::{Edge, LayerShell};

fn main() -> glib::ExitCode {
    let app = gtk4::Application::builder()
        .application_id("dev.lunebar.bench.gtkmin")
        .build();
    app.connect_activate(activate);
    app.run_with_args::<&str>(&[])
}

fn activate(app: &gtk4::Application) {
    let Some(display) = gdk::Display::default() else {
        eprintln!("gtkmin: no display");
        return;
    };
    let monitors = display.monitors();
    let labels: Vec<gtk4::Label> = (0..monitors.n_items())
        .filter_map(|i| monitors.item(i).and_downcast::<gdk::Monitor>())
        .map(|mon| bar(app, &mon))
        .collect();

    let tick = move || {
        let text = glib::DateTime::now_local()
            .and_then(|t| t.format("%a %-d %b  %H:%M:%S"))
            .unwrap_or_default();
        for label in &labels {
            label.set_text(&text);
        }
    };
    tick();
    glib::timeout_add_local(Duration::from_secs(1), move || {
        tick();
        glib::ControlFlow::Continue
    });
}

fn bar(app: &gtk4::Application, mon: &gdk::Monitor) -> gtk4::Label {
    let win = gtk4::ApplicationWindow::new(app);
    win.init_layer_shell();
    win.set_namespace(Some("gtkmin"));
    win.set_monitor(Some(mon));
    for edge in [Edge::Top, Edge::Left, Edge::Right] {
        win.set_anchor(edge, true);
    }
    win.auto_exclusive_zone_enable();
    win.set_default_size(-1, 32);
    let label = gtk4::Label::new(None);
    win.set_child(Some(&label));
    win.present();
    label
}
