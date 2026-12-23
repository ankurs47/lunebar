#pragma once

#include <gtk/gtk.h>

#include <cstdint>
#include <optional>
#include <string>

namespace lunebar::ui {

/// A paintable drawing `character` in the Nerd Font family, shaped with `context` (the image's, for
/// its font map and options). One reference, the caller's.
[[nodiscard]] GdkPaintable* glyph_new(char32_t character, PangoContext* context);

/// The layout drawn for a box of this size: the same one while the box and the context's state
/// stay. Owned by the glyph.
[[nodiscard]] PangoLayout* glyph_layout(GdkPaintable* glyph, double width, double height);

/// The installed family glyphs are drawn in, chosen once; nothing (and a warning, once, saying
/// which font to install) when there is no Nerd Font.
[[nodiscard]] std::optional<std::string> nerd_family(PangoContext* context);

/// Whether the Nerd Font family has `codepoint`.
[[nodiscard]] bool glyph_covered(PangoContext* context, std::uint32_t codepoint);

} // namespace lunebar::ui
