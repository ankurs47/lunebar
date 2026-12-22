#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::core {

/// Splits bytes into lines across reads: `\n` ends a line, a trailing `\r` is dropped and broken
/// UTF-8 is replaced. Each `push` hands back the lines it completed as one batch, joined by `\n`,
/// so a burst of lines is one crossing into JS.
class LineSplitter {
public:
    /// The longest line kept waiting for its `\n`; a longer one is passed on as it is, split
    /// there, so a program that never ends a line cannot fill memory.
    static constexpr std::size_t kMaxLine = 1024 * 1024;

    /// The lines `chunk` completes, or nothing when it completes none.
    [[nodiscard]] std::optional<std::string> push(std::string_view chunk);

    /// What is left at the end of the input, as a last line.
    [[nodiscard]] std::optional<std::string> finish();

private:
    std::string partial_;
};

} // namespace lunebar::core
