#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/icons.hpp"

#include "../src/glyph.hpp"

#include <gtk/gtk.h>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

using namespace lunebar;
using contract::HostError;
namespace fs = std::filesystem;

namespace {

struct ImageRef {
    ImageRef() : widget(g_object_ref_sink(gtk_image_new())) { ui::register_icons(); }
    ~ImageRef() { g_object_unref(widget); }
    ImageRef(const ImageRef&) = delete;
    ImageRef& operator=(const ImageRef&) = delete;

    [[nodiscard]] GtkImage* image() const { return GTK_IMAGE(widget); }
    [[nodiscard]] std::string icon_name() const {
        const char* name = gtk_image_get_icon_name(image());
        return name != nullptr ? name : "";
    }
    [[nodiscard]] GtkImageType kind() const { return gtk_image_get_storage_type(image()); }

    GtkWidget* widget;
};

struct TempDir {
    TempDir() : path(fs::temp_directory_path() / "lunebar-ui-icons-test") {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() { fs::remove_all(path); }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    fs::path path;
};

} // namespace

TEST_CASE("every embedded icon file is in the compiled resource", "[ui][icons]") {
    ImageRef ref;
    GtkIconTheme* theme = gtk_icon_theme_get_for_display(gdk_display_get_default());
    int count = 0;
    for (const auto& entry : fs::directory_iterator(LUNEBAR_ICON_DIR)) {
        if (entry.path().extension() == ".svg") {
            const auto name = entry.path().stem().string();
            CHECK(gtk_icon_theme_has_icon(theme, name.c_str()));
            ++count;
        }
    }
    CHECK(count > 100);
}

TEST_CASE("a theme icon is a name, or a file the config's folder has by that name", "[ui][icons]") {
    ImageRef ref;
    const TempDir dir;
    core::IconOverrides overrides(dir.path);
    ui::show_theme(ref.image(), "lunebar-app_generic-symbolic", overrides);
    CHECK(ref.icon_name() == "lunebar-app_generic-symbolic");

    std::ofstream(dir.path / "firefox.svg") << "<svg xmlns='http://www.w3.org/2000/svg'/>";
    ui::show_theme(ref.image(), "firefox", overrides);
    CHECK(ref.kind() == GTK_IMAGE_GICON);

    ui::show_nothing(ref.image());
    CHECK(ref.kind() == GTK_IMAGE_EMPTY);
}

TEST_CASE("an app shows its entry's icon, else one named after it, else the generic one",
          "[ui][icons]") {
    ImageRef ref;
    const TempDir dir;
    core::IconOverrides overrides(dir.path);
    std::ofstream(dir.path / "local-app.svg") << "<svg xmlns='http://www.w3.org/2000/svg'/>";
    std::ofstream(dir.path / "icon.svg") << "<svg xmlns='http://www.w3.org/2000/svg'/>";

    const auto entry = [](std::optional<std::string> icon) {
        return std::optional<core::AppEntry>(core::AppEntry{
            .id = "x", .name = "X", .icon = std::move(icon), .wm_class = {}, .actions = {}});
    };
    ui::show_app(ref.image(), entry((dir.path / "icon.svg").string()), "x", overrides);
    CHECK(ref.kind() == GTK_IMAGE_GICON);

    // A path that is gone (an uninstalled Flatpak): as if the entry had no icon.
    ui::show_app(ref.image(), entry("/no/such/icon.svg"), "nothing-here", overrides);
    CHECK(ref.icon_name() == "lunebar-app_generic-symbolic");

    // Nor does a path stat cannot answer for (here, too long) throw.
    const auto too_long = "/" + std::string(5000, 'a');
    CHECK_NOTHROW(ui::show_app(ref.image(), entry(too_long), "nothing-here", overrides));
    CHECK(ref.icon_name() == "lunebar-app_generic-symbolic");

    ui::show_app(ref.image(), entry("lunebar-alert-symbolic"), "nothing-here", overrides);
    CHECK(ref.icon_name() == "lunebar-alert-symbolic");

    ui::show_app(ref.image(), std::nullopt, "local-app", overrides);
    CHECK(ref.kind() == GTK_IMAGE_GICON);

    ui::show_app(ref.image(), std::nullopt, "nothing-here", overrides);
    CHECK(ref.icon_name() == "lunebar-app_generic-symbolic");
}

TEST_CASE("a glyph is a paintable, laid out once per size", "[ui][icons]") {
    ImageRef ref;
    ui::show_glyph(ref.image(), 0xF408);
    CHECK(ref.kind() == GTK_IMAGE_PAINTABLE);
    GdkPaintable* glyph = gtk_image_get_paintable(ref.image());
    REQUIRE(glyph != nullptr);
    CHECK(GTK_IS_SYMBOLIC_PAINTABLE(glyph));
    PangoLayout* first = ui::glyph_layout(glyph, 16, 16);
    CHECK(ui::glyph_layout(glyph, 16, 16) == first);
    CHECK(std::string(pango_layout_get_text(first)) == "\xEF\x90\x88");
    // A different size is shaped again, to its own font size.
    PangoLayout* larger = ui::glyph_layout(glyph, 32, 32);
    CHECK(larger != nullptr);
    const auto size = [](PangoLayout* layout) {
        return pango_font_description_get_size(pango_layout_get_font_description(layout));
    };
    // Before the next layout: shaping again drops the kept one, which `larger` is.
    const auto large = size(larger);
    CHECK(large > size(ui::glyph_layout(glyph, 16, 16)));
}

TEST_CASE("a number that is not a codepoint is not a glyph", "[ui][icons]") {
    ImageRef ref;
    CHECK_THROWS_AS(ui::show_glyph(ref.image(), -1), HostError);
    CHECK_THROWS_AS(ui::show_glyph(ref.image(), 0xD800), HostError);
    CHECK_THROWS_AS(ui::show_glyph(ref.image(), 0x110000), HostError);
}

TEST_CASE("glyph coverage answers whether or not a Nerd Font is installed", "[ui][icons]") {
    ImageRef ref;
    const bool first = ui::glyph_covers(0xF408);
    CHECK(ui::glyph_covers(0xF408) == first);
    CHECK_FALSE(ui::glyph_covers(0x110000));
}
