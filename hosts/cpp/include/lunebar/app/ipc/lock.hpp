#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

namespace lunebar::app::ipc {

/// The lock a running bar holds on its display: released when it is dropped, or the bar dies.
class InstanceLock {
public:
    /// The lock if it was free; none if a bar holds it; the reason it could not be tried.
    [[nodiscard]] static std::expected<std::optional<InstanceLock>, std::string>
    try_take(const std::filesystem::path& path);
    /// The pid the bar holding the lock wrote there.
    [[nodiscard]] static std::optional<int> holder(const std::filesystem::path& path);

    InstanceLock(InstanceLock&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    InstanceLock& operator=(InstanceLock&& other) noexcept;
    InstanceLock(const InstanceLock&) = delete;
    InstanceLock& operator=(const InstanceLock&) = delete;
    ~InstanceLock();

private:
    explicit InstanceLock(int fd) noexcept : fd_(fd) {}

    int fd_;
};

} // namespace lunebar::app::ipc
