#pragma once

#include <gdkmm/paintable.h>
#include <glibmm/object.h>
#include <gtkmm/symbolicpaintable.h>
#include <pangomm/context.h>
#include <pangomm/layout.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::ui {

/// A paintable drawing one character in the Nerd Font family, shaped with a Pango context (the
/// image's, for its font map and options). It has no intrinsic size, so the image sizes it by
/// `-gtk-icon-size`, and as a symbolic paintable it takes the CSS `color`. The interfaces are
/// bases before `Glib::Object`: glibmm adds each to the type, and that has to be before the first
/// instance exists, or the image gets a paintable it cannot read.
class Glyph final : public Gdk::Paintable, public Gtk::SymbolicPaintable, public Glib::Object {
public:
    [[nodiscard]] static Glib::RefPtr<Glyph> create(char32_t character,
                                                    const Glib::RefPtr<Pango::Context>& context);

    /// The layout drawn for a box of this size: the same one while the box and the context's state
    /// stay (scale, font options), so a glyph repaints at one size on every color or hover
    /// change.
    [[nodiscard]] Glib::RefPtr<Pango::Layout> layout(double width, double height);

protected:
    void snapshot_vfunc(const Glib::RefPtr<Gdk::Snapshot>& snapshot, double width,
                        double height) override;
    void snapshot_symbolic_vfunc(const Glib::RefPtr<Gdk::Snapshot>& snapshot, double width,
                                 double height, const std::vector<Gdk::RGBA>& colors) override;
    [[nodiscard]] Gdk::Paintable::Flags get_flags_vfunc() const override;

private:
    struct Shaped {
        Glib::RefPtr<Pango::Layout> layout;
        float x = 0;
        float y = 0;
    };

    Glyph(std::string text, Glib::RefPtr<Pango::Context> context, std::string family);

    [[nodiscard]] Shaped shape(double width, double height) const;
    [[nodiscard]] const Shaped& shaped(double width, double height);
    void draw(const Glib::RefPtr<Gdk::Snapshot>& snapshot, double width, double height,
              const Gdk::RGBA& color);

    std::string text_;
    Glib::RefPtr<Pango::Context> context_;
    std::string family_;
    // The last shaping, by what it was for: the box and the context's state.
    double kept_width_ = 0;
    double kept_height_ = 0;
    unsigned kept_serial_ = 0;
    Shaped kept_;
};

/// The installed family glyphs are drawn in, chosen once; nothing (and a warning, once, saying
/// which font to install) when there is no Nerd Font.
[[nodiscard]] std::optional<std::string> nerd_family(const Glib::RefPtr<Pango::Context>& context);

/// Whether the Nerd Font family has `codepoint`.
[[nodiscard]] bool glyph_covered(const Glib::RefPtr<Pango::Context>& context,
                                 std::uint32_t codepoint);

} // namespace lunebar::ui
