#include "lunebar/contract/js_error.hpp"

#include <cctype>
#include <charconv>

namespace lunebar::contract {

namespace {

std::string_view trimmed(std::string_view text) {
    constexpr std::string_view blanks = " \t\r";
    const auto first = text.find_first_not_of(blanks);
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(blanks) - first + 1);
}

// `file:12:3` as its file and line.
std::optional<StackFrame> place_of(std::string_view place) {
    const auto column = place.rfind(':');
    if (column == std::string_view::npos) {
        return std::nullopt;
    }
    const auto rest = place.substr(0, column);
    const auto colon = rest.rfind(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }
    const auto digits = rest.substr(colon + 1);
    StackFrame frame{std::string(rest.substr(0, colon)), 0};
    const auto [end, error] =
        std::from_chars(digits.data(), digits.data() + digits.size(), frame.line);
    if (error != std::errc{} || end != digits.data() + digits.size()) {
        return std::nullopt;
    }
    return frame;
}

} // namespace

JsError JsError::plain(std::string message) {
    JsError error;
    error.message = std::move(message);
    return error;
}

std::string JsError::describe() const {
    std::string out = name + ": " + message;
    auto trace = std::string_view(stack);
    while (!trace.empty() && (std::isspace(static_cast<unsigned char>(trace.back())) != 0)) {
        trace.remove_suffix(1);
    }
    if (!trace.empty()) {
        out.append("\n").append(trace);
    }
    return out;
}

std::optional<StackFrame> top_frame(std::string_view stack) {
    while (!stack.empty()) {
        const auto newline = stack.find('\n');
        auto frame = trimmed(stack.substr(0, newline));
        stack = newline == std::string_view::npos ? std::string_view{} : stack.substr(newline + 1);
        if (!frame.starts_with("at ")) {
            continue;
        }
        frame.remove_prefix(3);
        // `f (file:1:2)` has a function name; `file:1:2` has none, and its path may hold " (".
        if (frame.ends_with(')')) {
            if (const auto open = frame.rfind(" ("); open != std::string_view::npos) {
                frame = frame.substr(open + 2, frame.size() - open - 3);
            }
        }
        if (auto place = place_of(frame)) {
            return place;
        }
    }
    return std::nullopt;
}

} // namespace lunebar::contract
