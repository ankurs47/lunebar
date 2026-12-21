// The app from start to quit: GTK's startup, then the socket, signals, styles, monitors and the
// config watch, then the compositor and the first runtime; shutdown frees it all in turn.
use std::process::ExitCode;
use std::rc::Rc;

use gtk::prelude::*;
use gtk::{gio, glib};
use libc::{SIGHUP, SIGINT, SIGTERM};

use super::styles::Styles;
use super::{App, Settings};
use crate::host::files::FileWatch;
use crate::ipc::instance;
use crate::ipc::server::{Answer, Replied, Server};
use crate::platform::guard::Handlers;

/// Runs the bar until it quits; exits with 1 at once when another bar holds the display.
pub fn run(settings: Settings) -> ExitCode {
    let lock = match instance::claim(&settings.paths, settings.replace, instance::REPLACE_WAIT) {
        Ok(lock) => lock,
        Err(e) => {
            log::error!("{e}");
            return ExitCode::from(1);
        }
    };
    let gtk_app =
        gtk::Application::new(Some("dev.lunebar.Lunebar"), gio::ApplicationFlags::NON_UNIQUE);
    let app = App::new(gtk_app.clone(), settings, lock);
    let weak = Rc::downgrade(&app);
    gtk_app.connect_startup(move |_| {
        if let Some(app) = weak.upgrade() {
            app.startup();
        }
    });
    // Bars come from the config, not from activation; the handler keeps GIO from warning.
    gtk_app.connect_activate(|_| {});
    let weak = Rc::downgrade(&app);
    gtk_app.connect_shutdown(move |_| {
        if let Some(app) = weak.upgrade() {
            app.shutdown();
        }
    });
    let status = gtk_app.run_with_args::<&str>(&[]);
    ExitCode::from(status.get())
}

impl App {
    fn startup(self: &Rc<Self>) {
        if !gtk4_layer_shell::is_supported() {
            log::error!("the compositor doesn't support wlr-layer-shell");
            return self.gtk_app.quit();
        }
        *self.hold.borrow_mut() = Some(self.gtk_app.hold());
        pin_gtk_theme();
        self.follow_signals();
        self.listen();
        let display = gtk::gdk::Display::default().expect("GTK has started");
        let edit_errors = self.edit_errors.clone();
        let styles = Styles::new(&display, &self.config_dir, move |errors| {
            edit_errors.styles_parsed(errors)
        });
        *self.styles.borrow_mut() = Some(styles);
        crate::ui::icons::register(&display);
        self.follow_monitors(&display);
        self.follow_fullscreen();
        self.watch_config_files();
        self.start_compositor(display);
    }

    // Answers `lunebar msg` on the main loop; without the socket the bar runs on, unreachable.
    fn listen(self: &Rc<Self>) {
        let weak = Rc::downgrade(self);
        let answer: Answer = Rc::new(move |request| match weak.upgrade() {
            Some(app) => app.answer(request),
            None => Box::pin(std::future::ready(Err("the bar is quitting".to_owned()))),
        });
        let weak = Rc::downgrade(self);
        let replied: Replied = Rc::new(move || {
            if let Some(app) = weak.upgrade().filter(|app| app.quitting.get()) {
                app.gtk_app.quit();
            }
        });
        match Server::bind(&self.socket, answer, replied) {
            Ok(server) => *self.server.borrow_mut() = Some(server),
            Err(e) => log::error!("can't listen on {}: {e}", self.socket.display()),
        }
    }

    // A change to a config file reloads; the runtime says which files once it has loaded.
    fn watch_config_files(self: &Rc<Self>) {
        let weak = Rc::downgrade(self);
        *self.config_watch.borrow_mut() = Some(FileWatch::new(move |paths| {
            if let Some(app) = weak.upgrade() {
                log::info!(
                    "{} changed, reloading the config",
                    paths.first().map_or_else(String::new, |p| p.display().to_string())
                );
                app.reload();
            }
        }));
    }

    // The config runs once the capabilities are known (capabilities.md, "Static").
    fn start_compositor(self: &Rc<Self>, display: gtk::gdk::Display) {
        let (weak, compositor) = (Rc::downgrade(self), self.compositor.clone());
        let start = glib::spawn_future_local(async move {
            let restrictions = std::env::var("LUNEBAR_CAPS").unwrap_or_default();
            compositor.start(&display, &restrictions).await;
            if let Some(app) = weak.upgrade() {
                app.start_first_runtime();
            }
        });
        *self.compositor_start.borrow_mut() = Some(start);
    }

    // A clean exit on systemd's stop or Ctrl-C, so everything is freed; SIGHUP reloads.
    fn follow_signals(self: &Rc<Self>) {
        let mut sources = self.sources.borrow_mut();
        for signal in [SIGTERM, SIGINT] {
            let app = self.gtk_app.clone();
            sources.push(glib_unix::unix_signal_add_local(signal, move || {
                app.quit();
                glib::ControlFlow::Continue
            }));
        }
        let weak = Rc::downgrade(self);
        sources.push(glib_unix::unix_signal_add_local(SIGHUP, move || {
            if let Some(app) = weak.upgrade() {
                app.reload_requested();
            }
            glib::ControlFlow::Continue
        }));
    }

    // Outputs change on hotplug, and a new monitor's connector name arrives after the monitor does.
    fn follow_monitors(self: &Rc<Self>, display: &gtk::gdk::Display) {
        let monitors = display.monitors();
        let weak = Rc::downgrade(self);
        let id = monitors.connect_items_changed(move |list, position, _, added| {
            let Some(app) = weak.upgrade() else { return };
            app.forget_removed_monitors(list);
            (position..position + added)
                .filter_map(|i| list.item(i).and_downcast())
                .for_each(|m| app.follow_connector(&m));
            app.outputs_changed();
        });
        monitors
            .iter::<gtk::gdk::Monitor>()
            .filter_map(Result::ok)
            .for_each(|m| self.follow_connector(&m));
        *self.monitors_handler.borrow_mut() = Some(Handlers::new(&monitors, vec![id]));
    }

    // A window going fullscreen or leaving it shows or hides the bars with `hide_on_fullscreen`.
    fn follow_fullscreen(self: &Rc<Self>) {
        let weak = Rc::downgrade(self);
        self.services.follow_compositor(move || {
            if let Some(app) = weak.upgrade() {
                app.show_bars();
            }
        });
    }

    fn follow_connector(self: &Rc<Self>, monitor: &gtk::gdk::Monitor) {
        if self.connector_handlers.borrow().iter().any(|h| h.object() == monitor) {
            return;
        }
        let weak = Rc::downgrade(self);
        let id = monitor.connect_connector_notify(move |_| {
            if let Some(app) = weak.upgrade() {
                app.outputs_changed();
            }
        });
        self.connector_handlers.borrow_mut().push(Handlers::new(monitor, vec![id]));
    }

    // A monitor that left the list is no longer followed, nor kept alive by its handler.
    fn forget_removed_monitors(&self, list: &gio::ListModel) {
        let present: Vec<gtk::gdk::Monitor> = list.iter().filter_map(Result::ok).collect();
        self.connector_handlers.borrow_mut().retain(|h| present.contains(h.object()));
    }

    fn outputs_changed(&self) {
        self.compositor.outputs_changed();
        self.send_outputs();
    }

    fn shutdown(&self) {
        self.server.borrow_mut().take();
        // A `msg reload` still waiting hears the bar quit.
        self.reload_waiters.borrow_mut().clear();
        for id in self.sources.borrow_mut().drain(..) {
            id.remove();
        }
        self.monitors_handler.borrow_mut().take();
        self.connector_handlers.borrow_mut().clear();
        self.config_watch.borrow_mut().take();
        self.discard_windows();
        self.shutdown_runtimes();
        if let Some(start) = self.compositor_start.borrow_mut().take() {
            start.abort();
        }
        self.compositor.stop();
        self.styles.borrow_mut().take();
        self.hold.borrow_mut().take();
    }
}

// Pins GTK's built-in theme, so the bar looks the same on every machine and the base stylesheet
// styles one known theme (theming.md). `GTK_THEME` was taken out of the environment in `main`.
fn pin_gtk_theme() {
    if let Some(settings) = gtk::Settings::default() {
        settings.set_gtk_theme_name(Some("Default"));
    }
}
