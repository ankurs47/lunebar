#include "lunebar/contract/module_loader.hpp"

#include "lunebar/core/path.hpp"
#include "lunebar/core/text.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>

namespace lunebar::contract {

namespace {

core::Error cannot_import(std::string_view uri, std::string_view why) {
    return core::Error::failed(std::format("can't import '{}': {}", uri, why));
}

// A `file://` URI's path, percent-decoded. A malformed escape or a non-UTF-8 path is an error.
core::Result<std::string> file_uri_path(std::string_view uri) {
    auto rest = uri.substr(std::string_view("file://").size());
    const auto slash = rest.find('/');
    const auto host = rest.substr(0, slash);
    if (slash == std::string_view::npos || (!host.empty() && host != "localhost")) {
        return std::unexpected(cannot_import(uri, "not a local file path"));
    }
    const auto decoded = core::percent_decode(rest.substr(slash));
    if (!decoded) {
        return std::unexpected(cannot_import(uri, "malformed % escape"));
    }
    if (!core::is_valid_utf8(*decoded)) {
        return std::unexpected(cannot_import(uri, "not UTF-8"));
    }
    return core::normalize_path(*decoded);
}

// `name` against the folder of `base`, keeping a built-in base's prefix.
std::string relative_to(std::string_view base, std::string_view name) {
    const bool built_in = base.starts_with(kBuiltInPrefix);
    const std::string path =
        built_in ? "/" + std::string(base.substr(kBuiltInPrefix.size())) : std::string(base);
    const auto last_slash = path.rfind('/');
    const auto folder = last_slash == std::string::npos ? "" : path.substr(0, last_slash);
    auto joined = core::normalize_path(std::format("{}/{}", folder, name));
    if (!built_in) {
        return joined;
    }
    return std::string(kBuiltInPrefix) + joined.substr(joined.starts_with('/') ? 1 : 0);
}

} // namespace

core::Result<std::string> ModuleLoader::resolve(std::string_view base,
                                                std::string_view name) const {
    if (name == "lunebar") {
        return std::string(kLayerModule);
    }
    if (name.starts_with(kBuiltInPrefix)) {
        return std::string(kBuiltInPrefix) +
               core::normalize_path(name.substr(kBuiltInPrefix.size()));
    }
    if (name.starts_with("file://")) {
        return file_uri_path(name);
    }
    if (name.starts_with('/')) {
        return core::normalize_path(name);
    }
    if (name.starts_with("./") || name.starts_with("../")) {
        return relative_to(base, name);
    }
    return std::unexpected(core::Error::failed(
        std::format("can't resolve '{}': imports are relative ('./{}.js'), absolute, or 'lunebar'",
                    name, name)));
}

core::Result<std::string> ModuleLoader::load(std::string_view name) {
    if (name.starts_with(kBuiltInPrefix)) {
        const auto* file = embedded(name.substr(kBuiltInPrefix.size()));
        if (file == nullptr) {
            return std::unexpected(core::Error::failed(std::format("no built-in module {}", name)));
        }
        if (file->source.empty() && !file->bytecode.empty()) {
            return std::unexpected(
                core::Error::failed(std::format("built-in module {} is precompiled", name)));
        }
        return std::string(file->source);
    }
    std::ifstream in{std::string(name), std::ios::binary};
    std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (!in.is_open() || in.bad()) {
        return std::unexpected(core::Error::failed(std::format("can't read {}", name)));
    }
    if (std::ranges::find(loaded_, name) == loaded_.end()) {
        loaded_.emplace_back(name);
    }
    return source;
}

const EmbeddedFile* ModuleLoader::embedded(std::string_view path) const noexcept {
    const auto it = std::ranges::find(embedded_, path, &EmbeddedFile::path);
    return it == embedded_.end() ? nullptr : &*it;
}

} // namespace lunebar::contract
