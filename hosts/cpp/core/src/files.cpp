#include "lunebar/core/files.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/text.hpp"

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace lunebar::core {

std::optional<std::string> read_text_file(const std::string& path) {
    std::error_code ignored;
    if (std::filesystem::is_directory(path, ignored)) {
        fail(ErrorKind::Failed, "can't read {}: Is a directory", path);
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        if (errno == ENOENT) {
            return std::nullopt;
        }
        fail(ErrorKind::Failed, "can't read {}: {}", path, std::strerror(errno));
    }
    const std::string bytes((std::istreambuf_iterator<char>(file)),
                            std::istreambuf_iterator<char>());
    if (file.bad()) {
        fail(ErrorKind::Failed, "can't read {}: {}", path, std::strerror(errno));
    }
    return to_valid_utf8(bytes);
}

} // namespace lunebar::core
