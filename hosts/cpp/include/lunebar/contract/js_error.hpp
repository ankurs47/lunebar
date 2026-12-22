#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::contract {

/// An exception from JS, taken apart at the boundary (`docs/design/host.md`, "Entries").
struct JsError {
    std::string name = "Error";
    std::string message;
    std::string stack;
    /// The top frame's file (a module name) and line, when the error has one.
    std::optional<std::string> file;
    std::uint32_t line = 0;

    [[nodiscard]] static JsError plain(std::string message);
    /// `name: message`, then the stack when there is one.
    [[nodiscard]] std::string describe() const;

    [[nodiscard]] bool operator==(const JsError&) const = default;
};

struct StackFrame {
    std::string file;
    std::uint32_t line = 0;

    [[nodiscard]] bool operator==(const StackFrame&) const = default;
};

/// The file and line of a QuickJS stack's first frame: `    at f (file:12:3)` or `    at
/// file:12:3`.
[[nodiscard]] std::optional<StackFrame> top_frame(std::string_view stack);

} // namespace lunebar::contract
