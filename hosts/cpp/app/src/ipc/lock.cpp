#include "lunebar/app/ipc/lock.hpp"

#include <cerrno>
#include <charconv>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <sstream>
#include <sys/file.h>
#include <unistd.h>

namespace lunebar::app::ipc {

namespace {

std::string failure(const std::filesystem::path& path) {
    return std::format("{}: {}", path.string(), std::strerror(errno));
}

bool write_pid(int fd) {
    const auto text = std::format("{}\n", getpid());
    return ftruncate(fd, 0) == 0 && lseek(fd, 0, SEEK_SET) == 0 &&
           write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size());
}

} // namespace

std::expected<std::optional<InstanceLock>, std::string>
InstanceLock::try_take(const std::filesystem::path& path) {
    const int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) {
        return std::unexpected(failure(path));
    }
    InstanceLock lock(fd);
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        if (errno == EWOULDBLOCK) {
            return std::optional<InstanceLock>();
        }
        return std::unexpected(failure(path));
    }
    if (!write_pid(fd)) {
        return std::unexpected(failure(path));
    }
    return std::optional(std::move(lock));
}

std::optional<int> InstanceLock::holder(const std::filesystem::path& path) {
    std::ifstream file(path);
    std::stringstream text;
    text << file.rdbuf();
    const auto content = text.str();
    int pid = 0;
    const auto [end, error] = std::from_chars(content.data(), content.data() + content.size(), pid);
    if (error != std::errc() || end == content.data()) {
        return std::nullopt;
    }
    return pid;
}

InstanceLock& InstanceLock::operator=(InstanceLock&& other) noexcept {
    if (this != &other) {
        if (fd_ >= 0) {
            close(fd_);
        }
        fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
}

InstanceLock::~InstanceLock() {
    if (fd_ >= 0) {
        close(fd_);
    }
}

} // namespace lunebar::app::ipc
