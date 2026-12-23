#pragma once

#include <glib-object.h>
#include <gtk/gtk.h>

#include <vector>

namespace lunebar::ui {

/// A graph's values, as the boxed value of its `values` property.
struct Samples {
    std::vector<double> values;
};

/// The GType of `Samples`.
[[nodiscard]] GType samples_type();

/// A new `graph` (`docs/design/widgets.md`): a sparkline, area or bar chart of the values it is
/// given, drawn with GskPath. The line is CSS `color`, the area's fill is that colour faded, and
/// the dashed reference line is the colour of the `.reference` child node. Floating, like any GTK
/// constructor's. Properties: `values`, `kind` (`line`, `area`, `bars`), `min`, `max`, `reference`
/// (not finite for none: the data's own range, no line) and `smooth`.
[[nodiscard]] GtkWidget* make_graph();

} // namespace lunebar::ui
