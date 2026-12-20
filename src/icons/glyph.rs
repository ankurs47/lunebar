// Nerd Font glyphs as icons (icons.md, `style: 'glyph'`): a symbolic paintable that draws one
// character, so a glyph shows in the same GtkImage as any icon, sized by `-gtk-icon-size` and
// coloured by CSS `color`. Glyphs come from one installed Nerd Font family, never Pango's fallback:
// other fonts put their own characters at the same private-use codepoints (DejaVu Sans has U+F408).
use std::cell::RefCell;
use std::collections::HashMap;

use gtk::prelude::*;
use gtk::subclass::prelude::*;
use gtk::{gdk, glib, graphene, pango};

/// The font to install for glyphs.
const RECOMMENDED: &str = "Symbols Nerd Font";

glib::wrapper! {
    pub struct Glyph(ObjectSubclass<imp::Glyph>)
        @implements gdk::Paintable, gtk::SymbolicPaintable;
}

impl Glyph {
    /// `character` in the Nerd Font family, shaped with `context` (the image's, for its font map
    /// and options).
    pub fn new(character: char, context: &pango::Context) -> Self {
        let glyph: Self = glib::Object::new();
        *glyph.imp().text.borrow_mut() = character.to_string();
        *glyph.imp().context.borrow_mut() = Some(context.clone());
        *glyph.imp().family.borrow_mut() =
            nerd_family(context).unwrap_or_else(|| RECOMMENDED.to_owned());
        glyph
    }
}

/// Whether the Nerd Font family has `codepoint`; logs, once, which font to install when there is
/// no such family.
pub fn covered(context: &pango::Context, codepoint: u32) -> bool {
    thread_local! {
        static COVERED: RefCell<HashMap<u32, bool>> = RefCell::default();
    }
    let Some(family) = nerd_family(context) else { return false };
    COVERED.with_borrow_mut(|covered| {
        *covered.entry(codepoint).or_insert_with(|| has_character(context, &family, codepoint))
    })
}

// The installed family glyphs are drawn in, chosen once.
fn nerd_family(context: &pango::Context) -> Option<String> {
    thread_local! {
        static FAMILY: RefCell<Option<Option<String>>> = const { RefCell::new(None) };
    }
    FAMILY.with_borrow_mut(|family| {
        family
            .get_or_insert_with(|| {
                let map = context.font_map()?;
                let names: Vec<String> =
                    map.list_families().iter().map(|f| f.name().to_string()).collect();
                let chosen = pick_family(&names);
                if chosen.is_none() {
                    log::warn!(
                        "no Nerd Font is installed: install {RECOMMENDED} for icons: \
                         {{ style: 'glyph' }}; until then icons are the SVGs"
                    );
                }
                chosen
            })
            .clone()
    })
}

/// The best Nerd Font family of `names`: Symbols Nerd Font, else a monospaced one (its icons are
/// one width), else any.
fn pick_family(names: &[String]) -> Option<String> {
    let rank = |name: &str| match name {
        "Symbols Nerd Font Mono" => Some(0),
        "Symbols Nerd Font" => Some(1),
        n if n.ends_with("Nerd Font Mono") => Some(2),
        n if n.ends_with("Nerd Font") => Some(3),
        _ => None,
    };
    names.iter().filter_map(|n| rank(n).map(|r| (r, n))).min().map(|(_, n)| n.clone())
}

fn has_character(context: &pango::Context, family: &str, codepoint: u32) -> bool {
    let language = pango::Language::default();
    let mut description = pango::FontDescription::new();
    description.set_family(family);
    let Some(font) = context.load_font(&description) else { return false };
    let Ok(index) = i32::try_from(codepoint) else { return false };
    font.coverage(&language).get(index) != pango::CoverageLevel::None
}

mod imp {
    use super::*;

    #[derive(Default)]
    pub struct Glyph {
        pub text: RefCell<String>,
        pub context: RefCell<Option<pango::Context>>,
        pub family: RefCell<String>,
        /// The last shaping, by the box it was for.
        kept: RefCell<Option<((f64, f64), super::Shaped)>>,
    }

    #[glib::object_subclass]
    impl ObjectSubclass for Glyph {
        const NAME: &'static str = "LunebarGlyph";
        type Type = super::Glyph;
        type Interfaces = (gdk::Paintable, gtk::SymbolicPaintable);
    }

    impl ObjectImpl for Glyph {}

    impl PaintableImpl for Glyph {
        fn flags(&self) -> gdk::PaintableFlags {
            gdk::PaintableFlags::STATIC_SIZE | gdk::PaintableFlags::STATIC_CONTENTS
        }

        // No intrinsic size, so the image sizes it by `-gtk-icon-size`.
        fn snapshot(&self, snapshot: &gdk::Snapshot, width: f64, height: f64) {
            self.snapshot_symbolic(snapshot, width, height, &[]);
        }
    }

    impl SymbolicPaintableImpl for Glyph {
        // The character with its ink as large as a symbolic icon's, centred, in the foreground
        // colour.
        fn snapshot_symbolic(
            &self,
            snapshot: &gdk::Snapshot,
            width: f64,
            height: f64,
            colors: &[gdk::RGBA],
        ) {
            let Some(snapshot) = snapshot.downcast_ref::<gtk::Snapshot>() else { return };
            let Some(shaped) = self.shaped(width, height) else { return };
            snapshot.save();
            snapshot.translate(&graphene::Point::new(shaped.x, shaped.y));
            snapshot.append_layout(&shaped.layout, colors.first().unwrap_or(&gdk::RGBA::BLACK));
            snapshot.restore();
        }
    }

    impl Glyph {
        // The shaped layout for a box of this size, kept while the size stays: a glyph repaints
        // with the same size on every colour or hover change.
        pub(super) fn shaped(&self, width: f64, height: f64) -> Option<Shaped> {
            let size = (width, height);
            if let Some(kept) = self.kept.borrow().as_ref().filter(|(at, _)| *at == size) {
                return Some(kept.1.clone());
            }
            let context = self.context.borrow().clone()?;
            let shaped = self.shape(&context, width, height);
            self.kept.replace(Some((size, shaped.clone())));
            Some(shaped)
        }

        // The glyph at the size that makes its ink fill a symbolic icon's share, centred.
        fn shape(&self, context: &pango::Context, width: f64, height: f64) -> Shaped {
            let side = width.min(height);
            let layout = pango::Layout::new(context);
            layout.set_text(&self.text.borrow());
            self.set_size(&layout, side);
            let (ink, _) = layout.extents();
            let ink_side = f64::from(ink.width().max(ink.height())) / f64::from(pango::SCALE);
            self.set_size(&layout, fitted_size(side, ink_side));
            let (ink, _) = layout.pixel_extents();
            let x = (width - f64::from(ink.width())) / 2.0 - f64::from(ink.x());
            let y = (height - f64::from(ink.height())) / 2.0 - f64::from(ink.y());
            Shaped { layout, x: x as f32, y: y as f32 }
        }

        // `layout`'s font: the glyph's family, `size` pixels high.
        fn set_size(&self, layout: &pango::Layout, size: f64) {
            let mut description = pango::FontDescription::new();
            description.set_family(&self.family.borrow());
            description.set_absolute_size(size * f64::from(pango::SCALE));
            layout.set_font_description(Some(&description));
        }
    }
}

/// A glyph shaped for a box: the layout and where to draw it.
#[derive(Clone)]
struct Shaped {
    layout: pango::Layout,
    x: f32,
    y: f32,
}

/// How much of a symbolic icon's box its ink fills; the glyph's ink is scaled to the same.
const INK_FILL: f64 = 0.85;

/// How far the font may be scaled from the box's size, so a small mark (a dot, a dash) stays small.
const SCALE_RANGE: (f64, f64) = (0.5, 1.5);

/// The font size, in pixels, that makes a glyph whose ink is `ink_side` at `side` pixels fill
/// `INK_FILL` of a `side` box, within `SCALE_RANGE`.
fn fitted_size(side: f64, ink_side: f64) -> f64 {
    if side <= 0.0 || ink_side <= 0.0 {
        return side;
    }
    side * (side * INK_FILL / ink_side).clamp(SCALE_RANGE.0, SCALE_RANGE.1)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn names(list: &[&str]) -> Vec<String> {
        list.iter().map(|n| (*n).to_owned()).collect()
    }

    #[test]
    fn a_glyph_is_scaled_so_its_ink_fills_a_symbolic_icons_share() {
        // Ink 70% of the box at the box's size: grown to the 85% of the box.
        let size = fitted_size(16.0, 11.2);
        assert!((size - 16.0 * 0.85 / 0.7).abs() < 1e-9, "{size}");
        // Ink larger than the box shrinks the font; none at all leaves the size.
        assert!(fitted_size(16.0, 20.0) < 16.0);
        assert_eq!(fitted_size(16.0, 0.0), 16.0);
        // A 2px dot isn't blown up past the range.
        assert_eq!(fitted_size(16.0, 2.0), 24.0);
        assert_eq!(fitted_size(16.0, 100.0), 8.0);
        assert_eq!(fitted_size(0.0, 5.0), 0.0);
    }

    #[test]
    fn a_glyph_is_shaped_again_only_when_its_box_changes() {
        if gtk::init().is_err() {
            println!("skipped: no display");
            return;
        }
        let context = gtk::Label::new(None).pango_context();
        let glyph = Glyph::new('a', &context);
        let shaped = |w, h| glyph.imp().shaped(w, h).expect("a context").layout;
        let first = shaped(16.0, 16.0);
        assert_eq!(first, shaped(16.0, 16.0), "the same box reuses the layout");
        assert_ne!(first, shaped(24.0, 24.0), "another box shapes again");
    }

    #[test]
    fn prefers_the_symbols_font_then_a_monospaced_one() {
        let all = ["DejaVu Sans", "FiraCode Nerd Font", "JetBrainsMono Nerd Font Mono"];
        assert_eq!(pick_family(&names(&all)).as_deref(), Some("JetBrainsMono Nerd Font Mono"));
        let symbols = [&all[..], &["Symbols Nerd Font"]].concat();
        assert_eq!(pick_family(&names(&symbols)).as_deref(), Some("Symbols Nerd Font"));
        assert_eq!(pick_family(&names(&all[..2])).as_deref(), Some("FiraCode Nerd Font"));
        assert_eq!(pick_family(&names(&["DejaVu Sans", "Font Awesome 7 Brands"])), None);
    }
}
