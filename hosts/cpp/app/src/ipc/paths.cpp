#include "lunebar/app/ipc/paths.hpp"

#include <optional>
#include <sys/stat.h>

namespace lunebar::app::ipc {

namespace {

std::optional<std::string> set(const core::Environment& env, std::string_view name) {
    auto value = env(name);
    if (!value || value->empty()) {
        return std::nullopt;
    }
    return value;
}

std::expected<std::filesystem::path, std::string> default_socket(const core::Environment& env) {
    const auto runtime = set(env, "XDG_RUNTIME_DIR");
    if (!runtime) {
        return std::unexpected("XDG_RUNTIME_DIR is not set (or set LUNEBAR_SOCKET)");
    }
    const auto display = set(env, "WAYLAND_DISPLAY");
    if (!display) {
        return std::unexpected("WAYLAND_DISPLAY is not set (or set LUNEBAR_SOCKET)");
    }
    // A display may be given as a path; its name is what tells it from the others.
    const auto name = std::filesystem::path(*display).filename().string();
    return std::filesystem::path(*runtime) / "lunebar" / (name + ".sock");
}

} // namespace

std::expected<Paths, std::string> Paths::resolve(const core::Environment& env) {
    std::filesystem::path socket;
    if (const auto given = set(env, "LUNEBAR_SOCKET")) {
        socket = *given;
    } else if (auto found = default_socket(env)) {
        socket = std::move(*found);
    } else {
        return std::unexpected(std::move(found).error());
    }
    auto lock = socket;
    return Paths{.socket = std::move(socket), .lock = lock.replace_extension(".lock")};
}

std::error_code Paths::create_dir() const {
    std::error_code error;
    const auto folder = socket.parent_path();
    if (folder.empty() || std::filesystem::is_directory(folder, error)) {
        return {};
    }
    std::filesystem::create_directories(folder, error);
    if (!error) {
        std::filesystem::permissions(folder, std::filesystem::perms::owner_all,
                                     std::filesystem::perm_options::replace, error);
    }
    return error;
}

} // namespace lunebar::app::ipc
