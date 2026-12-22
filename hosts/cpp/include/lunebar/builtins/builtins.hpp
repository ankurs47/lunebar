#pragma once

#include "lunebar/contract/module_loader.hpp"

#include <span>
#include <string_view>

namespace lunebar::builtins {

/// The files embedded in the binary: the JS layer as precompiled `lunebar/index.js` and the CSS as
/// text, `data/style/base.css`. Generated at build time by `embed_builtins`.
[[nodiscard]] std::span<const contract::EmbeddedFile> embedded_files() noexcept;

/// The QuickJS-ng version that wrote the bytecode; `engine::check_bytecode_version` checks it.
[[nodiscard]] std::string_view bytecode_version() noexcept;

} // namespace lunebar::builtins
