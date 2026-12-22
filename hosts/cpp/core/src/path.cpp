#include "lunebar/core/path.hpp"

#include <vector>

namespace lunebar::core {

std::string normalize_path(std::string_view path) {
    const bool absolute = path.starts_with('/');
    std::vector<std::string_view> parts;
    while (!path.empty()) {
        const auto slash = path.find('/');
        const auto part = path.substr(0, slash);
        path = slash == std::string_view::npos ? std::string_view{} : path.substr(slash + 1);
        if (part.empty() || part == ".") {
            continue;
        }
        if (part == "..") {
            if (!parts.empty()) {
                parts.pop_back();
            }
            continue;
        }
        parts.push_back(part);
    }
    std::string out = absolute ? "/" : "";
    for (const auto part : parts) {
        if (out.size() > (absolute ? 1U : 0U)) {
            out.push_back('/');
        }
        out.append(part);
    }
    return out;
}

} // namespace lunebar::core
