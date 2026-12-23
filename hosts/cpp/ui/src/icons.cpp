#include "lunebar/ui/icons.hpp"

#include "lunebar/contract/host_error.hpp"

#include "glyph.hpp"

#include <giomm/fileicon.h>
#include <gtkmm/icontheme.h>
#include <pangomm/cairofontmap.h>

#include <algorithm>
#include <mutex>
#include <string>
#include <utility>

extern "C" void lunebar_icons_register_resource(void);

namespace lunebar::ui {

using contract::HostError;

namespace {

constexpr const char* kPrefix = "/org/lunebar/icons";

void show_path(Gtk::Image& image, const std::filesystem::path& path) {
    // giomm has no `FileIcon::create(file)`, so the C constructor's result is wrapped.
    const auto file = Gio::File::create_for_path(path.string());
    image.set(Glib::wrap(G_FILE_ICON(g_file_icon_new(file->gobj()))));
}

} // namespace

void register_icons() {
    const auto display = Gdk::Display::get_default();
    if (!display) {
        throw HostError::failed("no display to show icons on");
    }
    static std::once_flag once;
    std::call_once(once, lunebar_icons_register_resource);
    const auto theme = Gtk::IconTheme::get_for_display(display);
    const auto paths = theme->get_resource_path();
    if (!std::ranges::contains(paths, kPrefix)) {
        theme->add_resource_path(kPrefix);
    }
}

void show_nothing(Gtk::Image& image) {
    image.clear();
}

void show_theme(Gtk::Image& image, std::string_view name, core::IconOverrides& overrides) {
    if (const auto file = overrides.file(name)) {
        show_path(image, *file);
        return;
    }
    image.set_from_icon_name(std::string(name));
}

void show_file(Gtk::Image& image, const std::filesystem::path& path) {
    show_path(image, path);
}

void show_glyph(Gtk::Image& image, std::int64_t codepoint) {
    if (codepoint < 0 || std::cmp_greater(codepoint, G_MAXUINT32) ||
        g_unichar_validate(static_cast<gunichar>(codepoint)) == FALSE) {
        throw HostError::invalid("not a codepoint");
    }
    image.set(Glyph::create(static_cast<char32_t>(codepoint), image.get_pango_context()));
}

void show_app(Gtk::Image& image, const std::optional<core::AppEntry>& entry,
              std::string_view app_id, core::IconOverrides& overrides) {
    const auto theme = Gtk::IconTheme::get_for_display(image.get_display());
    const std::optional<std::string>* icon = entry ? &entry->icon : nullptr;
    const bool is_path = icon != nullptr && icon->has_value() && (*icon)->starts_with('/');
    // The path comes from a desktop file: one that cannot be read counts as gone.
    std::error_code unreadable;
    if (is_path && std::filesystem::is_regular_file(**icon, unreadable)) {
        show_path(image, **icon);
        return;
    }
    const auto known = [&](const std::string& name) {
        return overrides.file(name) || theme->has_icon(name);
    };
    std::string chosen(core::kAppGenericIcon);
    if (icon != nullptr && icon->has_value() && !is_path && known(**icon)) {
        chosen = **icon;
    } else if (known(std::string(app_id))) {
        chosen = std::string(app_id);
    }
    show_theme(image, chosen, overrides);
}

bool glyph_covers(std::uint32_t codepoint) {
    if (!Gdk::Display::get_default()) {
        return false;
    }
    // GTK's widgets draw with the same default Cairo font map, so this answers as a widget's
    // context would; coverage depends on the font alone. A Pango context needs no GTK, so it may
    // be released at exit.
    static const auto context = Pango::CairoFontMap::get_default()->create_context();
    return glyph_covered(context, codepoint);
}

} // namespace lunebar::ui
