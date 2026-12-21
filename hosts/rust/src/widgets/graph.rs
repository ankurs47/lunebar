// `w.graph` (widgets.md): a sparkline, area or bar chart of the values it's given, drawn with
// GskPath. The line is CSS `color`, the area's fill is that colour faded, and the dashed reference
// line is the colour of the `.reference` child node.
use gtk::glib;
use gtk::gsk;
use gtk::prelude::*;
use gtk::subclass::prelude::*;

use super::plot::Plot;

/// A graph's values, as a GObject property.
#[derive(Clone, Debug, Default, PartialEq, glib::Boxed)]
#[boxed_type(name = "LunebarSamples")]
pub struct Samples(pub Vec<f64>);

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, glib::Enum)]
#[enum_type(name = "LunebarGraphKind")]
pub enum GraphKind {
    #[default]
    Line,
    Area,
    Bars,
}

const LINE_WIDTH: f32 = 1.5;
const FILL_ALPHA: f32 = 0.25;
const DASH: [f32; 2] = [4.0, 3.0];

mod imp {
    use std::cell::{Cell, RefCell};

    use super::*;

    #[derive(glib::Properties)]
    #[properties(wrapper_type = super::Graph)]
    pub struct Graph {
        #[property(get, set)]
        pub values: RefCell<Samples>,
        #[property(get, set, builder(GraphKind::Line))]
        pub kind: Cell<GraphKind>,
        // A value that isn't finite is unset. GLib's range check refuses NaN, so these start at
        // NaN through `Default` below and are unset with infinity, which their range takes.
        /// The bottom of the scale; not finite for the data's.
        #[property(get, set, minimum = f64::NEG_INFINITY, maximum = f64::INFINITY)]
        pub min: Cell<f64>,
        /// The top of the scale; not finite for the data's.
        #[property(get, set, minimum = f64::NEG_INFINITY, maximum = f64::INFINITY)]
        pub max: Cell<f64>,
        /// Where the dashed line goes; not finite for none.
        #[property(get, set, minimum = f64::NEG_INFINITY, maximum = f64::INFINITY)]
        pub reference: Cell<f64>,
        #[property(get, set)]
        pub smooth: Cell<bool>,
        pub reference_node: RefCell<Option<gtk::Widget>>,
    }

    impl Default for Graph {
        fn default() -> Self {
            Self {
                values: RefCell::default(),
                kind: Cell::default(),
                min: Cell::new(f64::NAN),
                max: Cell::new(f64::NAN),
                reference: Cell::new(f64::NAN),
                smooth: Cell::new(false),
                reference_node: RefCell::default(),
            }
        }
    }

    #[glib::object_subclass]
    impl ObjectSubclass for Graph {
        const NAME: &'static str = "LunebarGraph";
        type Type = super::Graph;
        type ParentType = gtk::Widget;

        fn class_init(class: &mut Self::Class) {
            class.set_css_name("graph");
        }
    }

    #[glib::derived_properties]
    impl ObjectImpl for Graph {
        fn constructed(&self) {
            self.parent_constructed();
            let graph = self.obj();
            // Never shown: only its CSS colour is read.
            let node = gtk::Box::builder().css_classes(["reference"]).visible(false).build();
            node.set_parent(&*graph);
            self.reference_node.replace(Some(node.upcast()));
            graph.connect_notify_local(None, |g, _| g.queue_draw());
        }

        fn dispose(&self) {
            if let Some(node) = self.reference_node.take() {
                node.unparent();
            }
        }
    }

    impl WidgetImpl for Graph {
        fn snapshot(&self, snapshot: &gtk::Snapshot) {
            let graph = self.obj();
            let size = (graph.width() as f32, graph.height() as f32);
            let values = self.values.borrow();
            let kind = self.kind.get();
            let from_zero = kind == GraphKind::Bars;
            let Some(plot) = Plot::new(&values.0, self.min.get(), self.max.get(), from_zero, size)
            else {
                return;
            };
            let color = graph.color();
            let smooth = self.smooth.get();
            match kind {
                GraphKind::Line => stroke(snapshot, &line(&plot.points(&values.0), smooth), &color),
                GraphKind::Area => {
                    let points = plot.points(&values.0);
                    let faded = color.with_alpha(color.alpha() * FILL_ALPHA);
                    let fill = area(&points, plot.height, smooth);
                    snapshot.append_fill(&fill, gsk::FillRule::Winding, &faded);
                    stroke(snapshot, &line(&points, smooth), &color);
                }
                GraphKind::Bars => {
                    snapshot.append_fill(&bars(&plot, &values.0), gsk::FillRule::Winding, &color);
                }
            }
            self.draw_reference(snapshot, &plot);
        }
    }

    impl Graph {
        fn draw_reference(&self, snapshot: &gtk::Snapshot, plot: &Plot) {
            let value = self.reference.get();
            let node = self.reference_node.borrow();
            let (true, Some(node)) = (value.is_finite(), node.as_ref()) else { return };
            let y = plot.y(value);
            let path = gsk::PathBuilder::new();
            path.move_to(0.0, y);
            path.line_to(plot.width, y);
            let dashed = gsk::Stroke::new(1.0);
            dashed.set_dash(&DASH);
            snapshot.append_stroke(&path.to_path(), &dashed, &node.color());
        }
    }

    fn stroke(snapshot: &gtk::Snapshot, path: &gsk::Path, color: &gtk::gdk::RGBA) {
        snapshot.append_stroke(path, &gsk::Stroke::new(LINE_WIDTH), color);
    }
}

glib::wrapper! {
    pub struct Graph(ObjectSubclass<imp::Graph>) @extends gtk::Widget,
        @implements gtk::Accessible, gtk::Buildable, gtk::ConstraintTarget;
}

impl Graph {
    pub fn new() -> Self {
        glib::Object::new()
    }
}

impl Default for Graph {
    fn default() -> Self {
        Self::new()
    }
}

fn line(points: &[(f32, f32)], smooth: bool) -> gsk::Path {
    line_builder(points, smooth).to_path()
}

/// Through each point, or with `smooth` a curve through the midpoints between them, which never
/// overshoots the data.
fn line_builder(points: &[(f32, f32)], smooth: bool) -> gsk::PathBuilder {
    let path = gsk::PathBuilder::new();
    let Some((&(x, y), rest)) = points.split_first() else { return path };
    path.move_to(x, y);
    if !smooth {
        rest.iter().for_each(|&(x, y)| path.line_to(x, y));
        return path;
    }
    for pair in rest.windows(2) {
        let ((cx, cy), (nx, ny)) = (pair[0], pair[1]);
        path.quad_to(cx, cy, (cx + nx) / 2.0, (cy + ny) / 2.0);
    }
    if let Some(&(x, y)) = rest.last() {
        path.line_to(x, y);
    }
    path
}

/// The line closed along the bottom edge.
fn area(points: &[(f32, f32)], bottom: f32, smooth: bool) -> gsk::Path {
    let path = line_builder(points, smooth);
    if let (Some(first), Some(last)) = (points.first(), points.last()) {
        path.line_to(last.0, bottom);
        path.line_to(first.0, bottom);
        path.close();
    }
    path.to_path()
}

fn bars(plot: &Plot, values: &[f64]) -> gsk::Path {
    let path = gsk::PathBuilder::new();
    for (x, y, width, height) in plot.bars(values) {
        path.add_rect(&gtk::graphene::Rect::new(x, y, width, height));
    }
    path.to_path()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_area_is_the_line_closed_along_the_bottom() {
        let points = [(0.0, 10.0), (5.0, 4.0), (10.0, 8.0)];
        let line_bounds = line(&points, false).bounds().expect("bounds");
        let area_bounds = area(&points, 20.0, false).bounds().expect("bounds");
        // GTK's bounds may be larger than the path, so only containment is checked.
        assert!(line_bounds.y() + line_bounds.height() < 20.0, "the line stays above the bottom");
        assert!(area_bounds.y() <= line_bounds.y());
        assert!(area_bounds.y() + area_bounds.height() >= 20.0, "the area reaches the bottom");
        assert!(area(&[], 20.0, false).bounds().is_none());
    }
}
