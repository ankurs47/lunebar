// Nerd Font glyphs as icons (`style: 'glyph'`): a symbolic paintable that draws one character, so
// a glyph shows in the same GtkImage as any icon, sized by `-gtk-icon-size` and coloured by CSS
// `color`. Glyphs come from one installed Nerd Font family, never Pango's fallback: other fonts put
// their own characters at the same private-use codepoints (DejaVu Sans has U+F408).
#include "glyph.hpp"

#include "lunebar/core/icons.hpp"
#include "lunebar/core/log.hpp"

#include <gtk/gtk.h>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::ui {

namespace {

constexpr const char* kRecommended = "Symbols Nerd Font";

std::vector<std::string> family_names(PangoContext* context) {
    std::vector<std::string> names;
    PangoFontMap* map = pango_context_get_font_map(context);
    if (map == nullptr) {
        return names;
    }
    PangoFontFamily** families = nullptr;
    int count = 0;
    pango_font_map_list_families(map, &families, &count);
    for (int i = 0; i < count; ++i) {
        names.emplace_back(pango_font_family_get_name(families[i]));
    }
    g_free(static_cast<void*>(families));
    return names;
}

} // namespace

// The installed family glyphs are drawn in, chosen once.
std::optional<std::string> nerd_family(PangoContext* context) {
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

bool glyph_covered(PangoContext* context, std::uint32_t codepoint) {
    static std::map<std::uint32_t, bool> covered;
    const auto family = nerd_family(context);
    if (!family) {
        return false;
    }
    if (const auto known = covered.find(codepoint); known != covered.end()) {
        return known->second;
    }
    PangoFontDescription* description = pango_font_description_new();
    pango_font_description_set_family(description, family->c_str());
    PangoFont* font = pango_context_load_font(context, description);
    pango_font_description_free(description);
    bool has = false;
    if (font != nullptr && codepoint <= static_cast<std::uint32_t>(G_MAXINT)) {
        PangoCoverage* coverage = pango_font_get_coverage(font, pango_language_get_default());
        has = pango_coverage_get(coverage, static_cast<int>(codepoint)) != PANGO_COVERAGE_NONE;
        g_object_unref(coverage);
    }
    if (font != nullptr) {
        g_object_unref(font);
    }
    covered.emplace(codepoint, has);
    return has;
}

} // namespace lunebar::ui

namespace {

struct Shaped {
    PangoLayout* layout = nullptr;
    float x = 0;
    float y = 0;
};

} // namespace

struct LunebarGlyph {
    GObject parent;
    char* text;
    PangoContext* context;
    char* family;
    // The last shaping, by what it was for: the box and the context's state.
    double kept_width;
    double kept_height;
    guint kept_serial;
    Shaped kept;
};

struct LunebarGlyphClass {
    GObjectClass parent_class;
};

static void lunebar_glyph_paintable_init(GdkPaintableInterface* iface);
static void lunebar_glyph_symbolic_init(GtkSymbolicPaintableInterface* iface);

G_DEFINE_TYPE_WITH_CODE(LunebarGlyph, lunebar_glyph, G_TYPE_OBJECT,
                        G_IMPLEMENT_INTERFACE(GDK_TYPE_PAINTABLE, lunebar_glyph_paintable_init)
                            G_IMPLEMENT_INTERFACE(GTK_TYPE_SYMBOLIC_PAINTABLE,
                                                  lunebar_glyph_symbolic_init))

namespace {

void set_size(PangoLayout* layout, const char* family, double size) {
    PangoFontDescription* description = pango_font_description_new();
    pango_font_description_set_family(description, family);
    pango_font_description_set_absolute_size(description, size * PANGO_SCALE);
    pango_layout_set_font_description(layout, description);
    pango_font_description_free(description);
}

// The glyph at the size that makes its ink fill a symbolic icon's share, centred.
Shaped shape(LunebarGlyph* glyph, double width, double height) {
    const double side = std::min(width, height);
    PangoLayout* layout = pango_layout_new(glyph->context);
    pango_layout_set_text(layout, glyph->text, -1);
    set_size(layout, glyph->family, side);
    PangoRectangle ink;
    pango_layout_get_extents(layout, &ink, nullptr);
    const double ink_side = static_cast<double>(std::max(ink.width, ink.height)) / PANGO_SCALE;
    set_size(layout, glyph->family, lunebar::core::fitted_glyph_size(side, ink_side));
    pango_layout_get_pixel_extents(layout, &ink, nullptr);
    return {.layout = layout,
            .x = static_cast<float>(((width - ink.width) / 2.0) - ink.x),
            .y = static_cast<float>(((height - ink.height) / 2.0) - ink.y)};
}

// The shaped layout for a box of this size, kept while the size and the context's state (scale,
// font options) stay: a glyph repaints with the same size on every colour or hover change.
const Shaped& shaped(LunebarGlyph* glyph, double width, double height) {
    const guint serial = pango_context_get_serial(glyph->context);
    if (glyph->kept.layout == nullptr || glyph->kept_width != width ||
        glyph->kept_height != height || glyph->kept_serial != serial) {
        if (glyph->kept.layout != nullptr) {
            g_object_unref(glyph->kept.layout);
        }
        glyph->kept = shape(glyph, width, height);
        glyph->kept_width = width;
        glyph->kept_height = height;
        glyph->kept_serial = serial;
    }
    return glyph->kept;
}

void snapshot_glyph(GdkPaintable* paintable, GdkSnapshot* snapshot, double width, double height,
                    const GdkRGBA& color) {
    auto* glyph = reinterpret_cast<LunebarGlyph*>(paintable);
    const Shaped& layout = shaped(glyph, width, height);
    auto* target = GTK_SNAPSHOT(snapshot);
    gtk_snapshot_save(target);
    graphene_point_t at;
    graphene_point_init(&at, layout.x, layout.y);
    gtk_snapshot_translate(target, &at);
    gtk_snapshot_append_layout(target, layout.layout, &color);
    gtk_snapshot_restore(target);
}

// No intrinsic size, so the image sizes it by `-gtk-icon-size`.
void glyph_snapshot(GdkPaintable* paintable, GdkSnapshot* snapshot, double width, double height) {
    snapshot_glyph(paintable, snapshot, width, height, GdkRGBA{0, 0, 0, 1});
}

void glyph_snapshot_symbolic(GtkSymbolicPaintable* paintable, GdkSnapshot* snapshot, double width,
                             double height, const GdkRGBA* colors, gsize count) {
    snapshot_glyph(GDK_PAINTABLE(paintable), snapshot, width, height,
                   count > 0 ? colors[0] : GdkRGBA{0, 0, 0, 1});
}

GdkPaintableFlags glyph_flags(GdkPaintable* /*paintable*/) {
    return static_cast<GdkPaintableFlags>(GDK_PAINTABLE_STATIC_SIZE |
                                          GDK_PAINTABLE_STATIC_CONTENTS);
}

void glyph_finalize(GObject* object) {
    auto* glyph = reinterpret_cast<LunebarGlyph*>(object);
    if (glyph->kept.layout != nullptr) {
        g_object_unref(glyph->kept.layout);
    }
    g_clear_object(&glyph->context);
    g_free(glyph->text);
    g_free(glyph->family);
    G_OBJECT_CLASS(lunebar_glyph_parent_class)->finalize(object);
}

} // namespace

static void lunebar_glyph_paintable_init(GdkPaintableInterface* iface) {
    iface->snapshot = glyph_snapshot;
    iface->get_flags = glyph_flags;
}

static void lunebar_glyph_symbolic_init(GtkSymbolicPaintableInterface* iface) {
    iface->snapshot_symbolic = glyph_snapshot_symbolic;
}

static void lunebar_glyph_class_init(LunebarGlyphClass* klass) {
    G_OBJECT_CLASS(klass)->finalize = glyph_finalize;
}

static void lunebar_glyph_init(LunebarGlyph* /*glyph*/) {
}

namespace lunebar::ui {

GdkPaintable* glyph_new(char32_t character, PangoContext* context) {
    auto* glyph = static_cast<LunebarGlyph*>(g_object_new(lunebar_glyph_get_type(), nullptr));
    char utf8[8] = {};
    utf8[g_unichar_to_utf8(character, utf8)] = '\0';
    glyph->text = g_strdup(utf8);
    glyph->context = PANGO_CONTEXT(g_object_ref(context));
    glyph->family = g_strdup(nerd_family(context).value_or(kRecommended).c_str());
    return GDK_PAINTABLE(glyph);
}

PangoLayout* glyph_layout(GdkPaintable* glyph, double width, double height) {
    return shaped(reinterpret_cast<LunebarGlyph*>(glyph), width, height).layout;
}

} // namespace lunebar::ui
