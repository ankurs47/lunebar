#include "lunebar/core/css_imports.hpp"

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
               ("lunebar-css-imports-test-" + std::to_string(::getpid()))) {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() { fs::remove_all(path); }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    fs::path path;
};

} // namespace

TEST_CASE("import forms are read and comments are skipped", "[core][css]") {
    const auto* const css = R"(@import "a.css"; @import url(b.css); @import url( 'c.css' );
            /* @import "hidden.css"; */ @import 'd.css' screen;)";
    CHECK(core::css_import_targets(css) ==
          std::vector<std::string>{"a.css", "b.css", "c.css", "d.css"});
    CHECK(core::css_import_targets("/* unterminated @import 'x.css';").empty());
    CHECK(core::css_import_targets("/* c */ @import 'first.css';") ==
          std::vector<std::string>{"first.css"});
    CHECK(core::css_import_targets("a { color: red }").empty());
}

TEST_CASE("the closure follows local imports once", "[core][css]") {
    const TempDir dir;
    fs::create_directory(dir.path / "sub");
    std::ofstream(dir.path / "theme.css")
        << R"(@import "sub/size.css"; @import "missing.css"; @import url(https://x/y.css);)";
    std::ofstream(dir.path / "sub/size.css") << R"(@import "../theme.css";)";
    CHECK(core::css_import_closure(dir.path / "theme.css") ==
          std::vector<fs::path>{dir.path / "theme.css", dir.path / "sub/size.css",
                                dir.path / "missing.css"});
}

TEST_CASE("a bare file name's imports stay beside it, not under the root", "[core][css]") {
    const TempDir dir;
    std::ofstream(dir.path / "theme.css") << R"(@import "a.css";)";
    std::ofstream(dir.path / "a.css") << "";
    const auto before = fs::current_path();
    fs::current_path(dir.path);
    const auto closure = core::css_import_closure("theme.css");
    fs::current_path(before);
    CHECK(closure == std::vector<fs::path>{"theme.css", "a.css"});
}
