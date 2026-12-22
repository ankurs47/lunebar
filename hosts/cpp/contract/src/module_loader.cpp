#include "lunebar/contract/module_loader.hpp"

#include "lunebar/core/path.hpp"
#include "lunebar/core/text.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <system_error>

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
    if (decoded->contains('\0')) {
        return std::unexpected(cannot_import(uri, "contains a NUL"));
    }
    if (!core::is_valid_utf8(*decoded)) {
        return std::unexpected(cannot_import(uri, "not UTF-8"));
    }
    return core::normalize_path(*decoded);
}

// The whole file, or nothing when it is not a readable regular file (a folder opens fine on
// Linux and only fails when read).
std::optional<std::string> read_regular_file(const std::string& path) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) {
        return std::nullopt;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return std::nullopt; // no permission, or it went away since the check
    }
    std::string text;
    std::array<char, 16384> chunk;
    while (in.read(chunk.data(), chunk.size()) || in.gcount() > 0) {
        text.append(chunk.data(), static_cast<std::size_t>(in.gcount()));
    }
    return in.bad() ? std::nullopt : std::optional(std::move(text));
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
    auto source = read_regular_file(std::string(name));
    if (!source) {
        return std::unexpected(core::Error::failed(std::format("can't read {}", name)));
    }
    if (std::ranges::find(loaded_, name) == loaded_.end()) {
        loaded_.emplace_back(name);
    }
    return *std::move(source);
}

const EmbeddedFile* ModuleLoader::embedded(std::string_view path) const noexcept {
    const auto it = std::ranges::find(embedded_, path, &EmbeddedFile::path);
    return it == embedded_.end() ? nullptr : &*it;
}

} // namespace lunebar::contract
