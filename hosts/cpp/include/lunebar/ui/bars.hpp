#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/core/bar_plan.hpp"

#include <gdkmm/monitor.h>
#include <gtkmm/application.h>
#include <gtkmm/window.h>

#include <memory>
#include <string>
#include <string_view>

typedef struct _GtkWidget GtkWidget;

namespace lunebar::ui {

/// A placement from what the JS layer's `BarProvider` sent: `{ key, output, window: { name,
/// position, layer, height, exclusive, namespace, classes, margin, hide_on_fullscreen } }`.
/// Throws `HostError::invalid` when it has no key, output or window name.
[[nodiscard]] core::Placement placement_from_value(const contract::Value& value);

/// Every connected output's `{ connector, make, model, description }`; unknown fields are "". A
/// monitor whose connector is not known yet is left out until it is.
[[nodiscard]] contract::Value describe_outputs();

/// The fields of the output named `connector`, or just its connector when it is gone.
[[nodiscard]] contract::Value describe_output(std::string_view connector);

/// The monitor named `connector`; null when there is none (or no display).
[[nodiscard]] Glib::RefPtr<Gdk::Monitor> find_monitor(std::string_view connector);

/// "DP-3 (Dell Inc. DELL U2723QE)", for logs.
[[nodiscard]] std::string output_label(const contract::Value& output);

/// A layer-shell window anchored to its edge and across the output, unmapped until shown.
class BarWindow {
public:
    /// `app` ties the window to a `Gtk::Application` (which keeps the process running while it is
    /// open); null for a free-standing window.
    BarWindow(const Glib::RefPtr<Gtk::Application>& app, const core::Placement& placement,
              const Glib::RefPtr<Gdk::Monitor>& monitor);
    /// Takes the window down: its content leaves first, so the runtime's widgets are freed at once.
    ~BarWindow();

    BarWindow(const BarWindow&) = delete;
    BarWindow& operator=(const BarWindow&) = delete;

    [[nodiscard]] Gtk::Window& window() const noexcept { return *window_; }
    [[nodiscard]] const std::string& output() const noexcept { return output_; }
    [[nodiscard]] const core::WindowOptions& options() const noexcept { return options_; }
    /// Whether the active runtime has filled it.
    [[nodiscard]] bool has_content() const noexcept { return has_content_; }
    [[nodiscard]] bool shown() const;

    /// Maps or unmaps the window; unmapped, its layer surface and exclusive zone go.
    void show(bool wanted);
    /// Takes `widget` out of whatever holds it and makes it the window's content.
    void set_content(GtkWidget* widget);

private:
    // Not managed: GTK's toplevel list holds a reference too, and a close the compositor asks for
    // destroys the window, so this one stays a valid pointer until the destructor.
    std::unique_ptr<Gtk::Window> window_;
    std::string output_;
    core::WindowOptions options_;
    bool has_content_ = false;
};

} // namespace lunebar::ui
