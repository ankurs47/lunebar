#include "lunebar/contract/engine_host.hpp"
#include "lunebar/contract/js_error.hpp"
#include "lunebar/contract/module_loader.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <vector>

using namespace lunebar::contract;

namespace {

constexpr EmbeddedFile kFiles[] = {
    {"lunebar/index.js", "export {}"},
    {"lunebar/widgets/box.js", ""},
};

ModuleLoader loader() {
    return ModuleLoader(kFiles);
}

std::string resolved(std::string_view base, std::string_view name) {
    return loader().resolve(base, name).value();
}

std::string failure(std::string_view base, std::string_view name) {
    return loader().resolve(base, name).error().what();
}

} // namespace

TEST_CASE("the layer by its bare name", "[modules]") {
    REQUIRE(resolved("/home/u/init.js", "lunebar") == kLayerModule);
}

TEST_CASE("relative imports resolve against the importing module", "[modules]") {
    REQUIRE(resolved("/home/u/cfg/init.js", "./widgets/a.js") == "/home/u/cfg/widgets/a.js");
    REQUIRE(resolved("/home/u/cfg/w/a.js", "../b.js") == "/home/u/cfg/b.js");
    REQUIRE(resolved("lunebar:/lunebar/widgets/box.js", "../owner.js") ==
            "lunebar:/lunebar/owner.js");
    REQUIRE(resolved("lunebar:/lunebar/index.js", "./vendor/a/i.mjs") ==
            "lunebar:/lunebar/vendor/a/i.mjs");
    REQUIRE(resolved("lunebar:/index.js", "./a.js") == "lunebar:/a.js");
}

TEST_CASE("file URIs and absolute paths", "[modules]") {
    REQUIRE(resolved("", "file:///home/u/my%20cfg/init.js") == "/home/u/my cfg/init.js");
    REQUIRE(resolved("", "file://localhost/home/u/a.js") == "/home/u/a.js");
    REQUIRE(failure("", "file:///home/u/100%/init.js").contains("can't import"));
    REQUIRE(failure("", "file:///home/u/%ff.js").contains("not UTF-8"));
    REQUIRE(failure("", "file://elsewhere/a.js").contains("can't import"));
    REQUIRE(resolved("", "/home/u/./x/../init.js") == "/home/u/init.js");
    REQUIRE(resolved("", "lunebar:/lunebar/./a/../b.js") == "lunebar:/lunebar/b.js");
}

TEST_CASE("bare names other than lunebar are errors", "[modules]") {
    REQUIRE(failure("/a/init.js", "lodash").contains("can't resolve 'lodash'"));
}

namespace {

// A folder of its own per run, gone when the test ends however it ends.
class TempDir {
public:
    TempDir() {
        std::filesystem::path base = std::filesystem::temp_directory_path();
        for (unsigned attempt = 0;; ++attempt) {
            path_ = base / std::format("lunebar-modules-{}-{}", std::random_device{}(), attempt);
            if (std::filesystem::create_directory(path_)) {
                return;
            }
        }
    }
    ~TempDir() { std::filesystem::remove_all(path_); }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

} // namespace

TEST_CASE("loading records config files once", "[modules]") {
    const TempDir dir;
    const auto file = (dir.path() / "init.js").string();
    std::ofstream(file) << "export default {}";

    auto modules = loader();
    REQUIRE(modules.load(file).value() == "export default {}");
    REQUIRE(modules.load(file));
    REQUIRE(modules.loaded() == std::vector<std::string>{file});
    REQUIRE(modules.load(kLayerModule).value() == "export {}");
    REQUIRE(modules.loaded().size() == 1);
    REQUIRE(modules.load("lunebar:/missing.js").error().what() ==
            std::string("no built-in module lunebar:/missing.js"));
    REQUIRE_FALSE(modules.load((dir.path() / "absent.js").string()));
}

TEST_CASE("a folder is not a module", "[modules]") {
    const TempDir dir;
    auto modules = loader();
    REQUIRE_FALSE(modules.load(dir.path().string()));
    REQUIRE(modules.loaded().empty());
}

TEST_CASE("a NUL in a file URI is an error", "[modules]") {
    REQUIRE(failure("", "file:///home/u/a%00b.js").contains("can't import"));
}

TEST_CASE("top_frame reads QuickJS frames with and without a function name", "[js_error]") {
    const auto named =
        top_frame("    at load (/home/u/init.js:12:5)\n    at <anonymous> (x.js:3:1)\n");
    REQUIRE(named == StackFrame{"/home/u/init.js", 12});
    REQUIRE(top_frame("    at /home/u/a.js:7:1\n") == StackFrame{"/home/u/a.js", 7});
    REQUIRE(top_frame("    at lunebar:/lunebar/boot.js:3:1") ==
            StackFrame{"lunebar:/lunebar/boot.js", 3});
    REQUIRE_FALSE(top_frame(""));
    REQUIRE_FALSE(top_frame("    at native"));
}

TEST_CASE("JsError::describe appends the trimmed stack", "[js_error]") {
    JsError error = JsError::plain("boom");
    REQUIRE(error.describe() == "Error: boom");
    error.name = "TypeError";
    error.stack = "    at f (a.js:1:1)\n\n";
    REQUIRE(error.describe() == "TypeError: boom\n    at f (a.js:1:1)");
}

TEST_CASE("EngineHost hands over its functions once and queues deliveries in order",
          "[engine_host]") {
    std::vector<std::string> reported;
    EngineHost host(loader(), [&](Uncaught what, const JsError& error) {
        reported.push_back(std::string(describe(what)) + ": " + error.message);
    });
    host.add_with_args("one", [](const Args&) { return Value(1); });
    host.add_with_args("two", [](const Args&) { return Value(2); });

    auto functions = host.take_functions();
    REQUIRE(functions.size() == 2);
    REQUIRE(functions[1].name == "two");
    REQUIRE(functions[1].fn({}) == Value(2));
    REQUIRE(host.take_functions().empty());

    REQUIRE_FALSE(host.is_running());
    host.set_running(true);
    host.queue({1, "a", Value(1)});
    host.queue({2, "b", Value(2)});
    REQUIRE(host.next_queued()->callback == 1);
    host.clear_queue();
    REQUIRE_FALSE(host.next_queued());

    host.report(Uncaught::Job, JsError::plain("late"));
    REQUIRE(reported == std::vector<std::string>{"a promise job threw: late"});
}

TEST_CASE("top_frame keeps parentheses that belong to the path or the function", "[js_error]") {
    REQUIRE(top_frame("    at /home/u/my (copy)/a.js:7:1\n") ==
            StackFrame{"/home/u/my (copy)/a.js", 7});
    REQUIRE(top_frame("    at f (x) (/a.js:1:1)\n") == StackFrame{"/a.js", 1});
    REQUIRE_FALSE(top_frame("    at f (/a.js:12abc:1)\n"));
}

TEST_CASE("a file that cannot be opened is an error, not an empty module", "[modules]") {
    const TempDir dir;
    const auto file = dir.path() / "locked.js";
    std::ofstream(file) << "export {}";
    std::filesystem::permissions(file, std::filesystem::perms::none);
    // Root opens anything; the case only means something for an ordinary user.
    if (std::ifstream(file).is_open()) {
        SKIP("this user can read a mode 000 file");
    }
    auto modules = loader();
    REQUIRE_FALSE(modules.load(file.string()));
    REQUIRE(modules.loaded().empty());
}
