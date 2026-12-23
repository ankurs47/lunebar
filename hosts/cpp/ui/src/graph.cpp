#include "graph.hpp"

#include "lunebar/core/plot.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <ranges>
#include <span>
#include <utility>

// A GObject subclass of GtkWidget, written against the C API on purpose: a gtkmm-derived widget
// registers `gtkmm__*` types of its own, and `graph` has to show up as `LunebarGraph`.
namespace lunebar::ui {

namespace {

constexpr float kLineWidth = 1.5F;
constexpr float kFillAlpha = 0.25F;
constexpr std::array<float, 2> kDash{4.0F, 3.0F};

enum class Kind : std::uint8_t { Line, Area, Bars };

enum Property : std::uint8_t {
    PropValues = 1,
    PropKind,
    PropMin,
    PropMax,
    PropReference,
    PropSmooth,
    PropCount
};

struct Graph {
    GtkWidget parent;
    Samples* samples;
    Kind kind;
    // Not finite is unset: GLib's range check refuses NaN, so these start at NaN here and are
    // unset from outside with infinity, which their range takes.
    double min;
    double max;
    double reference;
    gboolean smooth;
    // Never shown: only its CSS colour is read.
    GtkWidget* reference_node;
};

struct GraphClass {
    GtkWidgetClass parent_class;
};

gpointer parent_class = nullptr;

using PathBuilder = std::unique_ptr<GskPathBuilder, decltype(&gsk_path_builder_unref)>;
using Path = std::unique_ptr<GskPath, decltype(&gsk_path_unref)>;
using Stroke = std::unique_ptr<GskStroke, decltype(&gsk_stroke_free)>;

PathBuilder new_builder() {
    return {gsk_path_builder_new(), gsk_path_builder_unref};
}

Path finish(const PathBuilder& builder) {
    return {gsk_path_builder_to_path(builder.get()), gsk_path_unref};
}

Stroke new_stroke(float width) {
    return {gsk_stroke_new(width), gsk_stroke_free};
}

// Through each point, or with `smooth` a curve through the midpoints between them, which never
// overshoots the data.
PathBuilder trace(std::span<const core::PlotPoint> points, bool smooth) {
    auto builder = new_builder();
    if (points.empty()) {
        return builder;
    }
    gsk_path_builder_move_to(builder.get(), points[0].x, points[0].y);
    const auto rest = points.subspan(1);
    if (!smooth) {
        for (const auto& point : rest) {
            gsk_path_builder_line_to(builder.get(), point.x, point.y);
        }
        return builder;
    }
    for (const auto window : rest | std::views::slide(2)) {
        const auto& [current, next] = std::pair{window[0], window[1]};
        gsk_path_builder_quad_to(builder.get(), current.x, current.y, (current.x + next.x) / 2,
                                 (current.y + next.y) / 2);
    }
    if (!rest.empty()) {
        gsk_path_builder_line_to(builder.get(), rest.back().x, rest.back().y);
    }
    return builder;
}

// The line closed along the bottom edge.
Path area(std::span<const core::PlotPoint> points, float bottom, bool smooth) {
    auto builder = trace(points, smooth);
    if (!points.empty()) {
        gsk_path_builder_line_to(builder.get(), points.back().x, bottom);
        gsk_path_builder_line_to(builder.get(), points.front().x, bottom);
        gsk_path_builder_close(builder.get());
    }
    return finish(builder);
}

Path bars_path(const core::Plot& plot, std::span<const double> values) {
    auto builder = new_builder();
    for (const auto& bar : plot.bars(values)) {
        const graphene_rect_t rect{{bar.x, bar.top}, {bar.width, bar.height}};
        gsk_path_builder_add_rect(builder.get(), &rect);
    }
    return finish(builder);
}

void stroke_path(GtkSnapshot* snapshot, const Path& path, const GdkRGBA& color) {
    const auto stroke = new_stroke(kLineWidth);
    gtk_snapshot_append_stroke(snapshot, path.get(), stroke.get(), &color);
}

void draw_reference(Graph* graph, GtkSnapshot* snapshot, const core::Plot& plot) {
    // Its node goes in `dispose`, which GTK may reach while a last frame is still drawn.
    if (!std::isfinite(graph->reference) || graph->reference_node == nullptr) {
        return;
    }
    const float y = plot.y(graph->reference);
    auto builder = new_builder();
    gsk_path_builder_move_to(builder.get(), 0, y);
    gsk_path_builder_line_to(builder.get(), plot.width(), y);
    const auto dashed = new_stroke(1.0F);
    gsk_stroke_set_dash(dashed.get(), kDash.data(), kDash.size());
    GdkRGBA color;
    gtk_widget_get_color(graph->reference_node, &color);
    gtk_snapshot_append_stroke(snapshot, finish(builder).get(), dashed.get(), &color);
}

void snapshot(GtkWidget* widget, GtkSnapshot* snapshot) {
    auto* const graph = reinterpret_cast<Graph*>(widget);
    const bool from_zero = graph->kind == Kind::Bars;
    const auto plot = core::Plot::make(graph->samples->values, graph->min, graph->max, from_zero,
                                       static_cast<float>(gtk_widget_get_width(widget)),
                                       static_cast<float>(gtk_widget_get_height(widget)));
    if (!plot) {
        return;
    }
    GdkRGBA color;
    gtk_widget_get_color(widget, &color);
    const bool smooth = graph->smooth != FALSE;
    if (graph->kind == Kind::Bars) {
        const auto bars = bars_path(*plot, graph->samples->values);
        gtk_snapshot_append_fill(snapshot, bars.get(), GSK_FILL_RULE_WINDING, &color);
    } else {
        const auto points = plot->points(graph->samples->values);
        if (graph->kind == Kind::Area) {
            GdkRGBA faded = color;
            faded.alpha *= kFillAlpha;
            gtk_snapshot_append_fill(snapshot, area(points, plot->height(), smooth).get(),
                                     GSK_FILL_RULE_WINDING, &faded);
        }
        stroke_path(snapshot, finish(trace(points, smooth)), color);
    }
    draw_reference(graph, snapshot, *plot);
}

GType kind_type() {
    static const std::array<GEnumValue, 4> values{{{static_cast<int>(Kind::Line), "LINE", "line"},
                                                   {static_cast<int>(Kind::Area), "AREA", "area"},
                                                   {static_cast<int>(Kind::Bars), "BARS", "bars"},
                                                   {0, nullptr, nullptr}}};
    static const GType type = g_enum_register_static("LunebarGraphKind", values.data());
    return type;
}

void set_property(GObject* object, guint id, const GValue* value, GParamSpec* spec) {
    auto* const graph = reinterpret_cast<Graph*>(object);
    switch (id) {
    case PropValues:
        graph->samples->values = [&] {
            const auto* const given = static_cast<const Samples*>(g_value_get_boxed(value));
            return given != nullptr ? given->values : std::vector<double>();
        }();
        break;
    case PropKind:
        graph->kind = static_cast<Kind>(g_value_get_enum(value));
        break;
    case PropMin:
        graph->min = g_value_get_double(value);
        break;
    case PropMax:
        graph->max = g_value_get_double(value);
        break;
    case PropReference:
        graph->reference = g_value_get_double(value);
        break;
    case PropSmooth:
        graph->smooth = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, spec);
        return;
    }
    gtk_widget_queue_draw(GTK_WIDGET(object));
}

void get_property(GObject* object, guint id, GValue* value, GParamSpec* spec) {
    auto* const graph = reinterpret_cast<Graph*>(object);
    switch (id) {
    case PropValues:
        g_value_set_boxed(value, graph->samples);
        break;
    case PropKind:
        g_value_set_enum(value, static_cast<int>(graph->kind));
        break;
    case PropMin:
        g_value_set_double(value, graph->min);
        break;
    case PropMax:
        g_value_set_double(value, graph->max);
        break;
    case PropReference:
        g_value_set_double(value, graph->reference);
        break;
    case PropSmooth:
        g_value_set_boolean(value, graph->smooth);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, spec);
    }
}

void dispose(GObject* object) {
    auto* const graph = reinterpret_cast<Graph*>(object);
    if (graph->reference_node != nullptr) {
        gtk_widget_unparent(std::exchange(graph->reference_node, nullptr));
    }
    G_OBJECT_CLASS(parent_class)->dispose(object);
}

void finalize(GObject* object) {
    delete std::exchange(reinterpret_cast<Graph*>(object)->samples, nullptr);
    G_OBJECT_CLASS(parent_class)->finalize(object);
}

void install_properties(GObjectClass* object_class) {
    constexpr auto flags = static_cast<GParamFlags>(G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);
    const auto number = [](const char* name) {
        return g_param_spec_double(name, name, name, -HUGE_VAL, HUGE_VAL, 0.0, G_PARAM_READWRITE);
    };
    g_object_class_install_property(
        object_class, PropValues,
        g_param_spec_boxed("values", "values", "values", samples_type(), flags));
    g_object_class_install_property(object_class, PropKind,
                                    g_param_spec_enum("kind", "kind", "kind", kind_type(),
                                                      static_cast<int>(Kind::Line), flags));
    g_object_class_install_property(object_class, PropMin, number("min"));
    g_object_class_install_property(object_class, PropMax, number("max"));
    g_object_class_install_property(object_class, PropReference, number("reference"));
    g_object_class_install_property(
        object_class, PropSmooth, g_param_spec_boolean("smooth", "smooth", "smooth", FALSE, flags));
}

void class_init(gpointer klass, gpointer /*data*/) {
    parent_class = g_type_class_peek_parent(klass);
    auto* const object_class = G_OBJECT_CLASS(klass);
    object_class->set_property = set_property;
    object_class->get_property = get_property;
    object_class->dispose = dispose;
    object_class->finalize = finalize;
    install_properties(object_class);
    auto* const widget_class = GTK_WIDGET_CLASS(klass);
    widget_class->snapshot = snapshot;
    gtk_widget_class_set_css_name(widget_class, "graph");
}

void instance_init(GTypeInstance* instance, gpointer /*klass*/) {
    auto* const graph = reinterpret_cast<Graph*>(instance);
    graph->samples = new Samples();
    graph->kind = Kind::Line;
    graph->min = graph->max = graph->reference = std::nan("");
    graph->smooth = FALSE;
    graph->reference_node = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(graph->reference_node, "reference");
    gtk_widget_set_visible(graph->reference_node, FALSE);
    gtk_widget_set_parent(graph->reference_node, GTK_WIDGET(instance));
}

GType graph_type() {
    static const GType type = g_type_register_static_simple(
        GTK_TYPE_WIDGET, "LunebarGraph", sizeof(GraphClass), class_init, sizeof(Graph),
        instance_init, static_cast<GTypeFlags>(0));
    return type;
}

} // namespace

GType samples_type() {
    static const GType type = g_boxed_type_register_static(
        "LunebarSamples",
        [](gpointer from) -> gpointer { return new Samples(*static_cast<Samples*>(from)); },
        [](gpointer samples) { delete static_cast<Samples*>(samples); });
    return type;
}

GtkWidget* make_graph() {
    return GTK_WIDGET(g_object_new(graph_type(), nullptr));
}

} // namespace lunebar::ui
