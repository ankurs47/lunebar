#include "lunebar/testing/temp_dir.hpp"

#include "../src/init.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <fstream>
#include <iterator>
#include <sstream>

using namespace lunebar;
using namespace lunebar::app;

namespace {

constexpr std::array kEmbedded{
    contract::EmbeddedFile{"data/init/init.js", "starter js"},
    contract::EmbeddedFile{"data/init/style.css", "starter css"},
    contract::EmbeddedFile{"data/init/jsconfig.json", "{}"},
    contract::EmbeddedFile{"data/init/matugen/colors.css", "colors"},
    contract::EmbeddedFile{"types/lunebar.d.ts", "type ConfigOverride"},
    contract::EmbeddedFile{"types/globals.d.ts", "globals"},
};

std::string read(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void write(const std::filesystem::path& file, const std::string& text) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::vector<std::string> names(const std::vector<InitResult>& done,
                               const std::filesystem::path& dir, InitOutcome outcome) {
    std::vector<std::string> out;
    for (const auto& result : done) {
        if (result.outcome == outcome) {
            out.push_back(std::filesystem::relative(result.path, dir).generic_string());
        }
    }
    return out;
}

} // namespace

TEST_CASE("init writes the starter config and the types", "[main][init]") {
    const testing::TempDir dir;
    const auto done = write_init(dir.path(), false, kEmbedded);
    REQUIRE(done);
    CHECK(names(*done, dir.path(), InitOutcome::Written) ==
          std::vector<std::string>{"init.js", "style.css", "jsconfig.json", "matugen/colors.css",
                                   "types/lunebar.d.ts", "types/globals.d.ts"});
    CHECK(read(dir.path() / "types/lunebar.d.ts") == "type ConfigOverride");
    CHECK(read(dir.path() / "init.js") == "starter js");
}

TEST_CASE("init keeps the starter files that exist and rewrites the types", "[main][init]") {
    const testing::TempDir dir;
    write(dir.path() / "init.js", "mine");
    write(dir.path() / "types/lunebar.d.ts", "old");
    const auto done = write_init(dir.path(), false, kEmbedded);
    REQUIRE(done);
    CHECK(names(*done, dir.path(), InitOutcome::Kept) == std::vector<std::string>{"init.js"});
    CHECK(read(dir.path() / "init.js") == "mine");
    CHECK(read(dir.path() / "types/lunebar.d.ts") == "type ConfigOverride");
}

TEST_CASE("init --types writes nothing else", "[main][init]") {
    const testing::TempDir dir;
    const auto done = write_init(dir.path(), true, kEmbedded);
    REQUIRE(done);
    CHECK(names(*done, dir.path(), InitOutcome::Written) ==
          std::vector<std::string>{"types/lunebar.d.ts", "types/globals.d.ts"});
    CHECK_FALSE(std::filesystem::exists(dir.path() / "init.js"));
}

TEST_CASE("init prints each file", "[main][init]") {
    const testing::TempDir dir;
    write(dir.path() / "init.js", "mine");
    std::ostringstream out;
    std::ostringstream err;
    CHECK(run_init(dir.path(), false, kEmbedded, out, err) == 0);
    CHECK(out.str().contains("kept " + (dir.path() / "init.js").string() + " (it exists)\n"));
    CHECK(out.str().contains("wrote " + (dir.path() / "style.css").string() + "\n"));
    CHECK(err.str().empty());
}

TEST_CASE("init fails with the file it can't write", "[main][init]") {
    const testing::TempDir dir;
    write(dir.path() / "types", "a file where the folder should be");
    std::ostringstream out;
    std::ostringstream err;
    CHECK(run_init(dir.path(), true, kEmbedded, out, err) == 1);
    CHECK(err.str().starts_with("lunebar: init: "));
}
