#include "lunebar/core/icons.hpp"

#include <algorithm>
#include <array>
#include <system_error>

namespace lunebar::core {

namespace {

constexpr double kInkFill = 0.85;
constexpr double kMinScale = 0.5;
constexpr double kMaxScale = 1.5;

std::optional<int> rank(std::string_view name) {
    if (name == "Symbols Nerd Font Mono") {
        return 0;
    }
    if (name == "Symbols Nerd Font") {
        return 1;
    }
    if (name.ends_with("Nerd Font Mono")) {
        return 2;
    }
    if (name.ends_with("Nerd Font")) {
        return 3;
    }
    return std::nullopt;
}

} // namespace

std::optional<std::filesystem::path> IconOverrides::file(std::string_view name) {
    if (name.empty() || name.contains('/')) {
        return std::nullopt;
    }
    if (const auto known = found_.find(name); known != found_.end()) {
        return known->second;
    }
    std::optional<std::filesystem::path> path;
    for (const std::string_view extension : std::array{"svg", "png"}) {
        auto candidate = dir_ / (std::string(name) + "." + std::string(extension));
        std::error_code ignored;
        if (std::filesystem::is_regular_file(candidate, ignored)) {
            path = std::move(candidate);
            break;
        }
    }
    found_.emplace(std::string(name), path);
    return path;
}

std::optional<std::string> pick_nerd_family(std::span<const std::string> names) {
    const std::string* best = nullptr;
    int best_rank = 0;
    for (const auto& name : names) {
        if (const auto r = rank(name); r && (best == nullptr || *r < best_rank)) {
            best = &name;
            best_rank = *r;
        }
    }
    return best != nullptr ? std::optional<std::string>(*best) : std::nullopt;
}

double fitted_glyph_size(double side, double ink_side) noexcept {
    if (side <= 0.0 || ink_side <= 0.0) {
        return side;
    }
    return side * std::clamp(side * kInkFill / ink_side, kMinScale, kMaxScale);
}

} // namespace lunebar::core
