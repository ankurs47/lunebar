#include "lunebar/ui/icons.hpp"

#include "lunebar/contract/host_error.hpp"

#include "glyph.hpp"

#include <gtk/gtk.h>

#include <format>
#include <mutex>
#include <string>

extern "C" GResource* lunebar_icons_get_resource(void);

namespace lunebar::ui {

using contract::HostError;

namespace {

constexpr const char* kPrefix = "/org/lunebar/icons";

void show_path(GtkImage* image, const std::filesystem::path& path) {
    GFile* file = g_file_new_for_path(path.c_str());
    GIcon* icon = g_file_icon_new(file);
    gtk_image_set_from_gicon(image, icon);
    g_object_unref(icon);
    g_object_unref(file);
}

} // namespace

void register_icons() {
    GdkDisplay* display = gdk_display_get_default();
    if (display == nullptr) {
        throw HostError::failed("no display to show icons on");
    }
    static std::once_flag once;
    std::call_once(once, [] { g_resources_register(lunebar_icons_get_resource()); });
    GtkIconTheme* theme = gtk_icon_theme_get_for_display(display);
    char** paths = gtk_icon_theme_get_resource_path(theme);
    bool added = false;
    for (char** path = paths; path != nullptr && *path != nullptr; ++path) {
        added = added || std::string_view(*path) == kPrefix;
    }
    g_strfreev(paths);
    if (!added) {
        gtk_icon_theme_add_resource_path(theme, kPrefix);
    }
}

void show_nothing(GtkImage* image) {
    gtk_image_clear(image);
}

void show_theme(GtkImage* image, std::string_view name, core::IconOverrides& overrides) {
    if (const auto file = overrides.file(name)) {
        show_path(image, *file);
        return;
    }
    gtk_image_set_from_icon_name(image, std::string(name).c_str());
}

void show_file(GtkImage* image, const std::filesystem::path& path) {
    show_path(image, path);
}

void show_glyph(GtkImage* image, std::int64_t codepoint) {
    if (codepoint < 0 || codepoint > G_MAXUINT32 ||
        !g_unichar_validate(static_cast<gunichar>(codepoint))) {
        throw HostError::invalid("not a codepoint");
    }
    GdkPaintable* glyph = glyph_new(static_cast<char32_t>(codepoint),
                                    gtk_widget_get_pango_context(GTK_WIDGET(image)));
    gtk_image_set_from_paintable(image, glyph);
    g_object_unref(glyph);
}

void show_app(GtkImage* image, const std::optional<core::AppEntry>& entry, std::string_view app_id,
              core::IconOverrides& overrides) {
    GtkIconTheme* theme = gtk_icon_theme_get_for_display(gtk_widget_get_display(GTK_WIDGET(image)));
    const std::optional<std::string>* icon = entry ? &entry->icon : nullptr;
    const bool is_path = icon != nullptr && icon->has_value() && (*icon)->starts_with('/');
    // The path comes from a desktop file: one that cannot be read counts as gone.
    std::error_code unreadable;
    if (is_path && std::filesystem::is_regular_file(**icon, unreadable)) {
        show_path(image, **icon);
        return;
    }
    const auto known = [&](const std::string& name) {
        return overrides.file(name) || gtk_icon_theme_has_icon(theme, name.c_str());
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
    if (gdk_display_get_default() == nullptr) {
        return false;
    }
    static GtkWidget* label = g_object_ref_sink(gtk_label_new(nullptr));
    return glyph_covered(gtk_widget_get_pango_context(label), codepoint);
}

} // namespace lunebar::ui
