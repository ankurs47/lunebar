#include "lunebar/core/icons.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <unistd.h>

using namespace lunebar;
namespace fs = std::filesystem;

namespace {

struct TempDir {
    // Per process, so test binaries running at once do not remove each other's files.
    TempDir()
        : path(fs::temp_directory_path() /
               ("lunebar-icon-overrides-test-" + std::to_string(::getpid()))) {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() { fs::remove_all(path); }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    fs::path path;
};

std::vector<std::string> names(std::initializer_list<const char*> list) {
    return {list.begin(), list.end()};
}

} // namespace

TEST_CASE("a file named after the icon replaces it", "[core][icons]") {
    const TempDir dir;
    std::ofstream(dir.path / "lunebar-cpu-symbolic.svg") << "<svg/>";
    std::ofstream(dir.path / "firefox.png") << "";
    core::IconOverrides overrides(dir.path);
    CHECK(overrides.file("lunebar-cpu-symbolic") == dir.path / "lunebar-cpu-symbolic.svg");
    CHECK(overrides.file("firefox") == dir.path / "firefox.png");
    CHECK_FALSE(overrides.file("chromium"));
    CHECK_FALSE(overrides.file("../firefox"));
    CHECK_FALSE(overrides.file(""));
    CHECK_FALSE(overrides.file(std::string("firefox.png\0x", 13)));
}

TEST_CASE("each icon name is looked up once", "[core][icons]") {
    const TempDir dir;
    core::IconOverrides overrides(dir.path);
    CHECK_FALSE(overrides.file("cpu"));
    std::ofstream(dir.path / "cpu.svg") << "<svg/>";
    CHECK_FALSE(overrides.file("cpu"));
}

TEST_CASE("the Symbols font is preferred, then a monospaced one", "[core][icons]") {
    const auto all = names({"DejaVu Sans", "FiraCode Nerd Font", "Symbols Nerd Font",
                            "JetBrainsMono Nerd Font Mono", "Symbols Nerd Font Mono"});
    CHECK(core::pick_nerd_family(all) == "Symbols Nerd Font Mono");
    const auto no_mono_symbols = names({"FiraCode Nerd Font", "JetBrainsMono Nerd Font Mono"});
    CHECK(core::pick_nerd_family(no_mono_symbols) == "JetBrainsMono Nerd Font Mono");
    CHECK(core::pick_nerd_family(names({"Symbols Nerd Font", "FiraCode Nerd Font"})) ==
          "Symbols Nerd Font");
    CHECK(core::pick_nerd_family(names({"FiraCode Nerd Font"})) == "FiraCode Nerd Font");
    CHECK_FALSE(core::pick_nerd_family(names({"DejaVu Sans", "Font Awesome 7 Brands"})));
    CHECK_FALSE(core::pick_nerd_family({}));
    // Equal rank: the name that sorts first, whichever order they come in.
    CHECK(core::pick_nerd_family(names({"Zed Nerd Font", "Abc Nerd Font"})) == "Abc Nerd Font");
    CHECK(core::pick_nerd_family(names({"Abc Nerd Font", "Zed Nerd Font"})) == "Abc Nerd Font");
}

TEST_CASE("a glyph is scaled so its ink fills a symbolic icon's share", "[core][icons]") {
    using Catch::Approx;
    CHECK(core::fitted_glyph_size(16.0, 16.0 * 0.7) == Approx(16.0 * 0.85 / 0.7));
    CHECK(core::fitted_glyph_size(16.0, 20.0) < 16.0);
    CHECK(core::fitted_glyph_size(16.0, 0.0) == Approx(16.0));
    CHECK(core::fitted_glyph_size(16.0, 2.0) == Approx(24.0));
    CHECK(core::fitted_glyph_size(16.0, 100.0) == Approx(8.0));
    CHECK(core::fitted_glyph_size(0.0, 5.0) == Approx(0.0));
}
