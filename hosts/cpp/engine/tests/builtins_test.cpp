#include "lunebar/builtins/builtins.hpp"
#include "lunebar/engine/bytecode.hpp"
#include "lunebar/engine/quickjs_engine.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>

using namespace lunebar;

namespace {

// `data/init/init.js` is what `lunebar init` writes, as text.
bool is_module(std::string_view path) {
    return !path.starts_with("data/") && (path.ends_with(".js") || path.ends_with(".mjs"));
}

} // namespace

TEST_CASE("the JS layer is embedded precompiled and the CSS as text", "[builtins]") {
    contract::ModuleLoader modules(builtins::embedded_files());
    const auto* index = modules.embedded("lunebar/index.js");
    REQUIRE(index != nullptr);
    REQUIRE(index->source.empty());
    REQUIRE_FALSE(index->bytecode.empty());
    REQUIRE(modules.embedded("lunebar/runtime/boot.js") != nullptr);
    const auto* base = modules.embedded("data/style/base.css");
    REQUIRE(base != nullptr);
    REQUIRE(base->source.contains('{'));
    REQUIRE(base->bytecode.empty());
    REQUIRE(modules.embedded("lunebar/missing.js") == nullptr);
    REQUIRE_FALSE(modules.load(contract::kLayerModule));
    REQUIRE(modules.loaded().empty());
}

TEST_CASE("every JS file is precompiled and the version matches the engine", "[builtins]") {
    int modules = 0;
    for (const auto& file : builtins::embedded_files()) {
        INFO(file.path);
        if (is_module(file.path)) {
            REQUIRE(file.source.empty());
            REQUIRE_FALSE(file.bytecode.empty());
            ++modules;
        } else {
            REQUIRE(file.bytecode.empty());
        }
    }
    REQUIRE(modules > 100);
    REQUIRE_NOTHROW(engine::check_bytecode_version(builtins::bytecode_version()));
    REQUIRE_THROWS_WITH(engine::check_bytecode_version("0.0.1"),
                        Catch::Matchers::ContainsSubstring("precompiled with QuickJS-ng 0.0.1"));
}

TEST_CASE("the precompiled layer loads: its graph links and only the host is missing",
          "[builtins]") {
    contract::EngineHost host(contract::ModuleLoader(builtins::embedded_files()),
                              [](contract::Uncaught, const contract::JsError&) {});
    const auto engine = engine::make_quickjs_engine(host);
    const auto result = engine->import(contract::kLayerModule);
    // Evaluating the layer needs `__host`, which this host does not have; what must not happen is
    // a module that fails to read or link.
    REQUIRE_FALSE(result);
    INFO(result.error().describe());
    REQUIRE_FALSE(result.error().message.contains("precompiled"));
    REQUIRE_FALSE(result.error().message.contains("could not load"));
    REQUIRE_FALSE(result.error().name == "SyntaxError");
}
