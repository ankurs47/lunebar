#include "lunebar/core/css_imports.hpp"

#include "lunebar/core/path.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace lunebar::core {

namespace {

constexpr std::string_view kImport = "@import";
constexpr std::string_view kWhitespace = " \t\r\n\f";
// What ends a target that is not quoted.
constexpr std::string_view kTargetEnd = " \t\r\n\f\"');";

std::string strip_comments(std::string_view css) {
    std::string out;
    while (true) {
        const auto start = css.find("/*");
        if (start == std::string_view::npos) {
            break;
        }
        out.append(css.substr(0, start));
        const auto end = css.find("*/", start + 2);
        css = end == std::string_view::npos ? std::string_view() : css.substr(end + 2);
    }
    out.append(css);
    return out;
}

std::string_view trim_start(std::string_view text) {
    const auto first = text.find_first_not_of(kWhitespace);
    return first == std::string_view::npos ? std::string_view() : text.substr(first);
}

// The target at the start of `rest`: quoted, or up to whitespace, a quote, `)` or `;`.
std::string_view target_of(std::string_view rest) {
    if (rest.starts_with("url(")) {
        rest = trim_start(rest.substr(4));
    }
    if (rest.empty()) {
        return {};
    }
    if (rest.front() == '"' || rest.front() == '\'') {
        const auto quote = rest.front();
        rest.remove_prefix(1);
        return rest.substr(0, rest.find(quote));
    }
    return rest.substr(0, rest.find_first_of(kTargetEnd));
}

void add_with_imports(const std::filesystem::path& path,
                      std::vector<std::filesystem::path>& files) {
    if (std::ranges::find(files, path) != files.end()) {
        return;
    }
    files.push_back(path);
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return;
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    // Empty for a bare name (`theme.css`): the imports stay relative to it, as to `/` for
    // `/theme.css`.
    const auto folder = path.parent_path();
    for (const auto& target : css_import_targets(text)) {
        if (!target.contains("://")) {
            add_with_imports(normalize_path((folder / target).string()), files);
        }
    }
}

} // namespace

std::vector<std::string> css_import_targets(std::string_view css) {
    const auto text = strip_comments(css);
    std::vector<std::string> found;
    std::string_view rest = text;
    while (true) {
        const auto at = rest.find(kImport);
        if (at == std::string_view::npos) {
            break;
        }
        rest = trim_start(rest.substr(at + kImport.size()));
        if (const auto target = target_of(rest); !target.empty()) {
            found.emplace_back(target);
        }
    }
    return found;
}

std::vector<std::filesystem::path> css_import_closure(const std::filesystem::path& path) {
    std::vector<std::filesystem::path> files;
    add_with_imports(path, files);
    return files;
}

} // namespace lunebar::core
