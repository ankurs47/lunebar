#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/icons.hpp"

#include "../src/glyph.hpp"

#include <gtkmm/icontheme.h>
#include <gtkmm/image.h>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

using namespace lunebar;
using contract::HostError;
namespace fs = std::filesystem;

namespace {

struct ImageRef {
    ImageRef() { ui::register_icons(); }

    [[nodiscard]] std::string icon_name() const { return image.get_icon_name(); }
    [[nodiscard]] Gtk::Image::Type kind() const { return image.get_storage_type(); }

    Gtk::Image image;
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
    const auto theme = Gtk::IconTheme::get_for_display(Gdk::Display::get_default());
    int count = 0;
    for (const auto& entry : fs::directory_iterator(LUNEBAR_ICON_DIR)) {
        if (entry.path().extension() == ".svg") {
            const auto name = entry.path().stem().string();
            CHECK(theme->has_icon(name));
            ++count;
        }
    }
    CHECK(count > 100);
}

TEST_CASE("a theme icon is a name, or a file the config's folder has by that name", "[ui][icons]") {
    ImageRef ref;
    const TempDir dir;
    core::IconOverrides overrides(dir.path);
    ui::show_theme(ref.image, "lunebar-app_generic-symbolic", overrides);
    CHECK(ref.icon_name() == "lunebar-app_generic-symbolic");

    std::ofstream(dir.path / "firefox.svg") << "<svg xmlns='http://www.w3.org/2000/svg'/>";
    ui::show_theme(ref.image, "firefox", overrides);
    CHECK(ref.kind() == Gtk::Image::Type::GICON);

    ui::show_nothing(ref.image);
    CHECK(ref.kind() == Gtk::Image::Type::EMPTY);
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
    ui::show_app(ref.image, entry((dir.path / "icon.svg").string()), "x", overrides);
    CHECK(ref.kind() == Gtk::Image::Type::GICON);

    // A path that is gone (an uninstalled Flatpak): as if the entry had no icon.
    ui::show_app(ref.image, entry("/no/such/icon.svg"), "nothing-here", overrides);
    CHECK(ref.icon_name() == "lunebar-app_generic-symbolic");

    // Nor does a path stat cannot answer for (here, too long) throw.
    const auto too_long = "/" + std::string(5000, 'a');
    CHECK_NOTHROW(ui::show_app(ref.image, entry(too_long), "nothing-here", overrides));
    CHECK(ref.icon_name() == "lunebar-app_generic-symbolic");

    ui::show_app(ref.image, entry("lunebar-alert-symbolic"), "nothing-here", overrides);
    CHECK(ref.icon_name() == "lunebar-alert-symbolic");

    ui::show_app(ref.image, std::nullopt, "local-app", overrides);
    CHECK(ref.kind() == Gtk::Image::Type::GICON);

    ui::show_app(ref.image, std::nullopt, "nothing-here", overrides);
    CHECK(ref.icon_name() == "lunebar-app_generic-symbolic");
}

TEST_CASE("a glyph is a paintable, laid out once per size", "[ui][icons]") {
    ImageRef ref;
    ui::show_glyph(ref.image, 0xF408);
    CHECK(ref.kind() == Gtk::Image::Type::PAINTABLE);
    const auto glyph = std::dynamic_pointer_cast<ui::Glyph>(ref.image.get_paintable());
    REQUIRE(glyph);
    CHECK(std::dynamic_pointer_cast<Gtk::SymbolicPaintable>(ref.image.get_paintable()));
    const auto first = glyph->layout(16, 16);
    CHECK(glyph->layout(16, 16) == first);
    CHECK(first->get_text() == "\xEF\x90\x88");
    // A different size is shaped again, to its own font size.
    const auto larger = glyph->layout(32, 32);
    REQUIRE(larger);
    const auto size = [](const Glib::RefPtr<Pango::Layout>& layout) {
        return layout->get_font_description().get_size();
    };
    CHECK(size(larger) > size(glyph->layout(16, 16)));
}

TEST_CASE("a number that is not a codepoint is not a glyph", "[ui][icons]") {
    ImageRef ref;
    CHECK_THROWS_AS(ui::show_glyph(ref.image, -1), HostError);
    CHECK_THROWS_AS(ui::show_glyph(ref.image, 0xD800), HostError);
    CHECK_THROWS_AS(ui::show_glyph(ref.image, 0x110000), HostError);
}

TEST_CASE("glyph coverage answers whether or not a Nerd Font is installed", "[ui][icons]") {
    ImageRef ref;
    const bool first = ui::glyph_covers(0xF408);
    CHECK(ui::glyph_covers(0xF408) == first);
    CHECK_FALSE(ui::glyph_covers(0x110000));
}
