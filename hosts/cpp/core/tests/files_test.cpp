#include "lunebar/core/error.hpp"
#include "lunebar/core/files.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <format>
#include <fstream>

using lunebar::core::Error;
using lunebar::core::read_text_file;

namespace {

/// A directory that is removed with it.
struct TempDir {
    TempDir()
        : path(std::filesystem::temp_directory_path() / std::format("lunebar-{}", counter++)) {
        std::filesystem::create_directories(path);
    }
    ~TempDir() { std::filesystem::remove_all(path); }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    std::filesystem::path path;
    static inline int counter = 0;
};

} // namespace

TEST_CASE("read_text_file reads a file, and says nothing for a missing one", "[core][files]") {
    const TempDir dir;
    const auto file = (dir.path / "data.json").string();
    CHECK_FALSE(read_text_file(file));

    std::ofstream(file, std::ios::binary) << "{\"n\":1}\n\xff";
    CHECK(read_text_file(file) == "{\"n\":1}\n\xEF\xBF\xBD");
}

TEST_CASE("read_text_file fails for what is not a readable file", "[core][files]") {
    const TempDir dir;
    CHECK_THROWS_AS(read_text_file(dir.path.string()), Error);
}
