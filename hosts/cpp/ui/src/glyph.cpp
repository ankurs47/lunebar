// Nerd Font glyphs as icons (`style: 'glyph'`): a symbolic paintable that draws one character, so
// a glyph shows in the same Gtk::Image as any icon, sized by `-gtk-icon-size` and coloured by CSS
// `color`. Glyphs come from one installed Nerd Font family, never Pango's fallback: other fonts put
// their own characters at the same private-use codepoints (DejaVu Sans has U+F408).
#include "glyph.hpp"

#include "lunebar/core/icons.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/core/lookup.hpp"

#include <gtkmm/snapshot.h>
#include <pangomm/fontdescription.h>
#include <pangomm/fontfamily.h>
#include <pangomm/fontmap.h>
#include <pangomm/language.h>

#include <algorithm>
#include <map>
#include <vector>

namespace lunebar::ui {

namespace {

constexpr const char* kRecommended = "Symbols Nerd Font";

std::vector<std::string> family_names(const Glib::RefPtr<Pango::Context>& context) {
    std::vector<std::string> names;
    if (const auto map = context->get_font_map()) {
        for (const auto& family : map->list_families()) {
            names.emplace_back(family->get_name());
        }
    }
    return names;
}

Pango::FontDescription font_of(const std::string& family, double size) {
    Pango::FontDescription description;
    description.set_family(family);
    description.set_absolute_size(size * Pango::SCALE);
    return description;
}

} // namespace

// The installed family glyphs are drawn in, chosen once.
std::optional<std::string> nerd_family(const Glib::RefPtr<Pango::Context>& context) {
    static std::optional<std::optional<std::string>> chosen;
    if (!chosen) {
        chosen = core::pick_nerd_family(family_names(context));
        if (!*chosen) {
            core::log_warn("icons",
                           "no Nerd Font is installed: install {} for icons: {{ style: 'glyph' }}; "
                           "until then icons are the SVGs",
                           kRecommended);
        }
    }
    return *chosen;
}

bool glyph_covered(const Glib::RefPtr<Pango::Context>& context, std::uint32_t codepoint) {
    static std::map<std::uint32_t, bool> covered;
    const auto family = nerd_family(context);
    if (!family) {
        return false;
    }
    if (const auto* const known = core::find_mapped(covered, codepoint)) {
        return *known;
    }
    Pango::FontDescription description;
    description.set_family(*family);
    bool has = false;
    if (const auto font = context->load_font(description);
        font && codepoint <= static_cast<std::uint32_t>(G_MAXINT)) {
        // The context's language, which Pango starts at its default one; pangomm has no binding
        // for `pango_language_get_default()` itself.
        has = font->get_coverage(context->get_language())->get(static_cast<int>(codepoint)) !=
              Pango::Coverage::Level::NONE;
    }
    covered.emplace(codepoint, has);
    return has;
}

Glyph::Glyph(std::string text, Glib::RefPtr<Pango::Context> context, std::string family)
    // The interface bases come first: see the class. The type has the name the tests and the
    // inspector show, not the one glibmm makes from the C++ class.
    : Glib::ObjectBase("LunebarGlyph"), text_(std::move(text)), context_(std::move(context)),
      family_(std::move(family)) {
}

Glib::RefPtr<Glyph> Glyph::create(char32_t character, const Glib::RefPtr<Pango::Context>& context) {
    char utf8[8] = {};
    utf8[g_unichar_to_utf8(character, utf8)] = '\0';
    return Glib::make_refptr_for_instance(
        new Glyph(utf8, context, nerd_family(context).value_or(kRecommended)));
}

// The glyph at the size that makes its ink fill a symbolic icon's share, centred.
Glyph::Shaped Glyph::shape(double width, double height) const {
    const double side = std::min(width, height);
    auto layout = Pango::Layout::create(context_);
    layout->set_text(text_);
    layout->set_font_description(font_of(family_, side));
    Pango::Rectangle ink;
    Pango::Rectangle logical;
    layout->get_extents(ink, logical);
    const double ink_side =
        static_cast<double>(std::max(ink.get_width(), ink.get_height())) / Pango::SCALE;
    layout->set_font_description(font_of(family_, core::fitted_glyph_size(side, ink_side)));
    layout->get_pixel_extents(ink, logical);
    return {.layout = std::move(layout),
            .x = static_cast<float>(((width - ink.get_width()) / 2.0) - ink.get_x()),
            .y = static_cast<float>(((height - ink.get_height()) / 2.0) - ink.get_y())};
}

// The shaped layout for a box of this size, kept while the size and the context's state (scale,
// font options) stay.
const Glyph::Shaped& Glyph::shaped(double width, double height) {
    const unsigned serial = context_->get_serial();
    if (!kept_.layout || kept_width_ != width || kept_height_ != height || kept_serial_ != serial) {
        kept_ = shape(width, height);
        kept_width_ = width;
        kept_height_ = height;
        kept_serial_ = serial;
    }
    return kept_;
}

Glib::RefPtr<Pango::Layout> Glyph::layout(double width, double height) {
    return shaped(width, height).layout;
}

void Glyph::draw(const Glib::RefPtr<Gdk::Snapshot>& snapshot, double width, double height,
                 const Gdk::RGBA& color) {
    const Shaped& shaping = shaped(width, height);
    const auto target = std::dynamic_pointer_cast<Gtk::Snapshot>(snapshot);
    if (!target) {
        return; // not a GtkSnapshot, which GTK always passes: nothing to draw on
    }
    target->save();
    target->translate(Gdk::Graphene::Point(shaping.x, shaping.y));
    target->append_layout(shaping.layout, color);
    target->restore();
}

void Glyph::snapshot_vfunc(const Glib::RefPtr<Gdk::Snapshot>& snapshot, double width,
                           double height) {
    draw(snapshot, width, height, Gdk::RGBA(0, 0, 0, 1));
}

void Glyph::snapshot_symbolic_vfunc(const Glib::RefPtr<Gdk::Snapshot>& snapshot, double width,
                                    double height, const std::vector<Gdk::RGBA>& colors) {
    draw(snapshot, width, height, colors.empty() ? Gdk::RGBA(0, 0, 0, 1) : colors.front());
}

Gdk::Paintable::Flags Glyph::get_flags_vfunc() const {
    return Gdk::Paintable::Flags::STATIC_SIZE | Gdk::Paintable::Flags::STATIC_CONTENTS;
}

} // namespace lunebar::ui
