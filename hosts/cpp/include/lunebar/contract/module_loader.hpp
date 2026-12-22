#pragma once

#include "lunebar/core/error.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::contract {

/// An embedded built-in: `path` under `js/` (`lunebar/index.js`) or `data/...`. A JS module is
/// precompiled: it has `bytecode` (the engine's own format) and no `source`.
struct EmbeddedFile {
    std::string_view path;
    std::string_view source;
    std::string_view bytecode = {};
};

/// The prefix of built-in modules' names.
inline constexpr std::string_view kBuiltInPrefix = "lunebar:/";
/// What `import ... from 'lunebar'` loads.
inline constexpr std::string_view kLayerModule = "lunebar:/lunebar/index.js";

/// Module names and sources (`docs/design/host.md`, "Modules and embedded assets"). Built-ins are
/// embedded and named `lunebar:/<path>`; the config's files are absolute paths. The loader records
/// every config file it reads, the list of files reload watches.
class ModuleLoader {
public:
    explicit ModuleLoader(std::span<const EmbeddedFile> embedded) noexcept : embedded_(embedded) {}

    /// The name `name` imported from the module `base` refers to.
    [[nodiscard]] core::Result<std::string> resolve(std::string_view base,
                                                    std::string_view name) const;
    /// The source of the module `name`, as `resolve` returned it.
    [[nodiscard]] core::Result<std::string> load(std::string_view name);
    /// Every embedded file.
    [[nodiscard]] std::span<const EmbeddedFile> files() const noexcept { return embedded_; }
    /// An embedded file by its path under `js/` or `data/`.
    [[nodiscard]] const EmbeddedFile* embedded(std::string_view path) const noexcept;
    /// The config files read so far, in the order they loaded.
    [[nodiscard]] const std::vector<std::string>& loaded() const noexcept { return loaded_; }

private:
    std::span<const EmbeddedFile> embedded_;
    std::vector<std::string> loaded_;
};

} // namespace lunebar::contract
