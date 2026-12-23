#include "lunebar/platform/posix_secret_files.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/text.hpp"

#include <array>
#include <cerrno>
#include <fcntl.h>
#include <format>
#include <string_view>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace lunebar::platform {

namespace {

[[noreturn]] void fail(const std::filesystem::path& path, std::string_view why) {
    throw core::Error::failed(std::format("secret: {}: {}", path.string(), why));
}

// Read on a pool thread, where `strerror`'s shared buffer is not safe.
[[noreturn]] void fail_errno(const std::filesystem::path& path, int error) {
    fail(path, std::generic_category().message(error));
}

/// A descriptor that closes itself.
class Descriptor {
public:
    explicit Descriptor(int fd) noexcept : fd_(fd) {}
    ~Descriptor() {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;

    [[nodiscard]] int get() const noexcept { return fd_; }

private:
    int fd_;
};

void check_owner_only(const std::filesystem::path& path, int fd) {
    struct stat info{};
    if (::fstat(fd, &info) != 0) {
        fail_errno(path, errno);
    }
    if (!S_ISREG(info.st_mode)) {
        fail(path, "not a regular file");
    }
    const auto mode = static_cast<unsigned>(info.st_mode) & 0777U;
    if ((mode & 077U) != 0) {
        throw core::Error::failed(std::format(
            "secret: {} is readable by others (mode {:o}); chmod 600 it", path.string(), mode));
    }
}

std::string read_all(const std::filesystem::path& path, int fd) {
    std::string text;
    std::array<char, 4096> buffer{};
    for (;;) {
        const auto count = ::read(fd, buffer.data(), buffer.size());
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count < 0) {
            fail_errno(path, errno);
        }
        if (count == 0) {
            // The text is never in the message: it is the secret.
            if (!core::is_valid_utf8(text)) {
                fail(path, "not valid UTF-8");
            }
            return text;
        }
        text.append(buffer.data(), static_cast<std::size_t>(count));
    }
}

} // namespace

std::optional<std::string> PosixSecretFiles::read(const std::filesystem::path& path) {
    // Not blocking on open, so a FIFO with no writer is refused below instead of waited for.
    const Descriptor file(::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
    if (file.get() < 0) {
        if (errno == ENOENT) {
            return std::nullopt;
        }
        fail_errno(path, errno);
    }
    check_owner_only(path, file.get());
    return read_all(path, file.get());
}

} // namespace lunebar::platform
