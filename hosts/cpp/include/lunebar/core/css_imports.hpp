#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::core {

/// The targets of `css`'s `@import` rules as written: `@import "a.css";`, `url(a.css)`,
/// `url('a.css')`. Rules inside comments do not count.
[[nodiscard]] std::vector<std::string> css_import_targets(std::string_view css);

/// `path` and every local file it imports, directly or through others, each once, in the order
/// found. A file that cannot be read is included (creating it should reload) but not followed; an
/// import with a URL scheme is not a local file.
[[nodiscard]] std::vector<std::filesystem::path>
css_import_closure(const std::filesystem::path& path);

} // namespace lunebar::core
