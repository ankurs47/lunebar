#include "lunebar/core/log.hpp"
#include "lunebar/testing/fake_file_watcher.hpp"
#include "lunebar/ui/styles.hpp"

#include <gtk/gtk.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <unistd.h>

using namespace lunebar;
namespace fs = std::filesystem;

namespace {

constexpr contract::EmbeddedFile kEmbedded[] = {
    {"data/style/base.css", ".probe { color: rgb(1,0,0); } .base-only { color: rgb(9,0,0); }"},
    {"data/themes/default/theme.css", ".probe { color: rgb(2,0,0); }"},
    {"data/themes/warm/theme.css", ".probe { color: rgb(3,0,0); }"},
};

struct TempDir {
    // Per process, so test binaries running at once do not remove each other's files.
    TempDir()
        : path(fs::temp_directory_path() / ("lunebar-styles-test-" + std::to_string(::getpid()))) {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() { fs::remove_all(path); }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    void write(const std::string& name, const std::string& text) const {
        fs::create_directories((path / name).parent_path());
        std::ofstream(path / name, std::ios::trunc) << text;
    }

    fs::path path;
};

// The red channel (0-255) a widget with the CSS class gets: which sheet won.
int red_of(const char* css_class) {
    GtkWidget* label = g_object_ref_sink(gtk_label_new("x"));
    gtk_widget_add_css_class(label, css_class);
    GdkRGBA color;
    gtk_widget_get_color(label, &color);
    g_object_unref(label);
    return static_cast<int>(std::lround(color.red * 255.0F));
}

struct Fixture {
    TempDir dir;
    testing::FakeFileWatcher watcher;
    std::vector<std::vector<std::string>> reports;

    std::unique_ptr<ui::Styles> make() {
        return std::make_unique<ui::Styles>(
            gdk_display_get_default(), dir.path, kEmbedded, watcher,
            [this](const std::vector<std::string>& errors) { reports.push_back(errors); });
    }
};

} // namespace

TEST_CASE("the base, the palette and style.css are layered, the last winning", "[ui][styles]") {
    Fixture f;
    f.dir.write("style.css", ".probe { color: rgb(4,0,0); }");
    const auto styles = f.make();
    CHECK(red_of("probe") == 4);
    CHECK(red_of("base-only") == 9);
    CHECK(f.reports.empty());
}

TEST_CASE("a missing style.css applies nothing until it is created", "[ui][styles]") {
    Fixture f;
    const auto styles = f.make();
    CHECK(red_of("probe") == 2);
    f.dir.write("style.css", ".probe { color: rgb(4,0,0); }");
    f.watcher.changed((f.dir.path / "style.css").string());
    CHECK(red_of("probe") == 4);
}

TEST_CASE("a reload that does not parse keeps the previous styles and reports its error",
          "[ui][styles]") {
    Fixture f;
    f.dir.write("style.css", ".probe { color: rgb(5,0,0); }");
    const auto styles = f.make();
    const auto path = (f.dir.path / "style.css").string();
    f.dir.write("style.css", ".probe { color: ; }\n.other { colour: nonsense }\n");
    f.watcher.changed(path);
    CHECK(red_of("probe") == 5);
    REQUIRE(f.reports.size() == 1);
    REQUIRE_FALSE(f.reports[0].empty());
    CHECK_THAT(f.reports[0][0], Catch::Matchers::StartsWith("style.css:1:"));
    f.dir.write("style.css", ".probe { color: rgb(6,0,0); }");
    f.watcher.changed(path);
    CHECK(red_of("probe") == 6);
    REQUIRE(f.reports.size() == 2);
    CHECK(f.reports[1].empty());
}

TEST_CASE("the first load applies even with errors", "[ui][styles]") {
    Fixture f;
    f.dir.write("style.css", ".probe { color: rgb(7,0,0); } .broken { color: ; }");
    const auto styles = f.make();
    CHECK(red_of("probe") == 7);
    REQUIRE(f.reports.size() == 1);
}

TEST_CASE("a theme goes over the palette, and an unknown one keeps the current", "[ui][styles]") {
    Fixture f;
    const auto styles = f.make();
    styles->configure("warm", true);
    CHECK(red_of("probe") == 3);
    styles->configure("nowhere", true);
    CHECK(red_of("probe") == 3);
    styles->configure("default", true);
    CHECK(red_of("probe") == 2);
}

TEST_CASE("the base stylesheet can be left out", "[ui][styles]") {
    Fixture f;
    const auto styles = f.make();
    styles->configure("default", false);
    CHECK(red_of("base-only") != 9);
    styles->configure("default", true);
    CHECK(red_of("base-only") == 9);
}

TEST_CASE("a config theme comes before a built-in one", "[ui][styles]") {
    Fixture f;
    f.dir.write("themes/warm/theme.css", ".probe { color: rgb(8,0,0); }");
    const auto styles = f.make();
    styles->configure("warm", true);
    CHECK(red_of("probe") == 8);
}

TEST_CASE("what a stylesheet imports is watched, and changing it reloads", "[ui][styles]") {
    Fixture f;
    f.dir.write("style.css", "@import \"part.css\";");
    f.dir.write("part.css", ".probe { color: rgb(10,0,0); }");
    const auto styles = f.make();
    CHECK(red_of("probe") == 10);
    const auto watched = f.watcher.watched();
    CHECK(std::ranges::count(watched, (f.dir.path / "part.css").string()) == 1);
    f.dir.write("part.css", ".probe { color: rgb(11,0,0); }");
    f.watcher.changed((f.dir.path / "part.css").string());
    CHECK(red_of("probe") == 11);
}

TEST_CASE("a reload that drops the watch of the file that changed is safe", "[ui][styles]") {
    Fixture f;
    f.dir.write("style.css", "@import \"part.css\";");
    f.dir.write("part.css", ".probe { color: rgb(10,0,0); }");
    const auto styles = f.make();
    const auto part = (f.dir.path / "part.css").string();
    // style.css stops importing the partial; the partial's own event comes first, and the reload
    // it runs ends the partial's watch from inside that watch's callback.
    f.dir.write("style.css", ".probe { color: rgb(12,0,0); }");
    f.watcher.changed(part);
    CHECK(red_of("probe") == 12);
    CHECK(std::ranges::count(f.watcher.watched(), part) == 0);
}

TEST_CASE("destroying the styles removes the sheets and the watches", "[ui][styles]") {
    Fixture f;
    f.dir.write("style.css", ".probe { color: rgb(4,0,0); }");
    {
        const auto styles = f.make();
        CHECK_FALSE(f.watcher.watched().empty());
    }
    CHECK(f.watcher.watched().empty());
    CHECK(red_of("probe") != 4);
}
