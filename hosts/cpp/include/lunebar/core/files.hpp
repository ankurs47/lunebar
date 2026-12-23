#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace lunebar::core {

/// The contents of the file at `path` as text (broken UTF-8 replaced), or nothing when it does not
/// exist. Blocks: run it on the thread pool. Throws `Error::failed` for any other failure.
[[nodiscard]] std::optional<std::string> read_text_file(const std::string& path);

/// A watch on a file; destroying it stops it, and nothing is reported after.
class FileWatch {
public:
    virtual ~FileWatch() = default;
};

/// Watches files for changes (`GioFileWatcher` in the bar, a fake in tests).
class FileWatcher {
public:
    virtual ~FileWatcher() = default;

    /// Calls `on_change` once after a file's events settle (a save is often several), whether the
    /// file exists yet or not. Throws `Error` when the path cannot be watched.
    [[nodiscard]] virtual std::unique_ptr<FileWatch>
    watch(std::string path, std::move_only_function<void()> on_change) = 0;
};

} // namespace lunebar::core
