#include "lunebar/app/ipc/client.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <format>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <utility>

namespace lunebar::app::ipc {

namespace {

using Clock = std::chrono::steady_clock;

class Stream {
public:
    explicit Stream(int fd) noexcept : fd_(fd) {}
    ~Stream() {
        if (fd_ >= 0) {
            close(fd_);
        }
    }
    Stream(Stream&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;
    Stream& operator=(Stream&&) = delete;

    [[nodiscard]] int fd() const noexcept { return fd_; }

private:
    int fd_;
};

std::string reason() {
    return std::strerror(errno);
}

std::expected<Stream, Failure> connect_to(const std::filesystem::path& socket) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const auto text = socket.string();
    if (text.size() >= sizeof(address.sun_path)) {
        return std::unexpected(Failure{.kind = Failure::Kind::Broken,
                                       .message = std::format("{}: the path is too long", text)});
    }
    std::memcpy(address.sun_path, text.c_str(), text.size());
    Stream stream(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (stream.fd() < 0 ||
        ::connect(stream.fd(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        return std::unexpected(
            Failure{.kind = Failure::Kind::NoBar,
                    .message = std::format("no bar is running ({}: {})", text, reason())});
    }
    return stream;
}

// Waits until `fd` can do `events`; false when the deadline passes first.
bool ready(int fd, short events, Clock::time_point deadline) {
    while (true) {
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
        if (left <= std::chrono::milliseconds::zero()) {
            return false;
        }
        pollfd watched{.fd = fd, .events = events, .revents = 0};
        const int count =
            poll(&watched, 1, static_cast<int>(std::min<long long>(left.count(), 1000)));
        if (count > 0) {
            return true;
        }
        if (count < 0 && errno != EINTR) {
            return false;
        }
    }
}

std::expected<void, std::string> write_all(int fd, std::string_view text,
                                           Clock::time_point deadline) {
    while (!text.empty()) {
        if (!ready(fd, POLLOUT, deadline)) {
            return std::unexpected("it did not take the request in time");
        }
        const auto sent = send(fd, text.data(), text.size(), MSG_NOSIGNAL);
        if (sent < 0 && errno != EINTR && errno != EAGAIN) {
            return std::unexpected(reason());
        }
        text.remove_prefix(static_cast<std::size_t>(std::max<ssize_t>(sent, 0)));
    }
    return {};
}

// The bytes up to the end of the reply's line, or until the bar closes the connection.
std::expected<std::string, std::string> read_line(int fd, Clock::time_point deadline) {
    std::string bytes;
    std::array<char, 4096> chunk{};
    while (!bytes.contains('\n')) {
        if (!ready(fd, POLLIN, deadline)) {
            return std::unexpected("it did not reply in time");
        }
        const auto count = read(fd, chunk.data(), chunk.size());
        if (count < 0 && errno != EINTR) {
            return std::unexpected(reason());
        }
        if (count == 0) {
            break;
        }
        bytes.append(chunk.data(), static_cast<std::size_t>(std::max<ssize_t>(count, 0)));
    }
    return bytes;
}

std::expected<Reply, std::string> exchange(int fd, const Request& request,
                                           Clock::time_point deadline) {
    if (auto written = write_all(fd, request_line(request), deadline); !written) {
        return std::unexpected(std::move(written).error());
    }
    const auto line = read_line(fd, deadline);
    if (!line) {
        return std::unexpected(line.error());
    }
    if (line->empty()) {
        return std::unexpected("it closed the connection without replying");
    }
    return parse_reply(*line);
}

} // namespace

std::expected<Reply, Failure> send(const std::filesystem::path& socket, const Request& request,
                                   std::chrono::milliseconds limit) {
    const auto stream = connect_to(socket);
    if (!stream) {
        return std::unexpected(stream.error());
    }
    auto reply = exchange(stream->fd(), request, Clock::now() + limit);
    if (!reply) {
        return std::unexpected(Failure{.kind = Failure::Kind::Broken,
                                       .message = "talking to the bar: " + reply.error()});
    }
    return *std::move(reply);
}

std::expected<bool, std::string> reload_if_running(const std::filesystem::path& socket) {
    const auto sent = send(socket, Request::of("reload"));
    if (!sent) {
        if (sent.error().kind == Failure::Kind::NoBar) {
            return false;
        }
        return std::unexpected(sent.error().message);
    }
    if (!*sent) {
        return std::unexpected(sent->error());
    }
    return true;
}

} // namespace lunebar::app::ipc
