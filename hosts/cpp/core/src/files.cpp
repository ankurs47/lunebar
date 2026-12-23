#include "lunebar/core/files.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/text.hpp"

#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

namespace lunebar::core {

std::optional<std::string> read_text_file(const std::string& path) {
    std::error_code ignored;
    if (std::filesystem::is_directory(path, ignored)) {
        fail(ErrorKind::Failed, "can't read {}: Is a directory", path);
    }
    std::ifstream file(path, std::ios::binary);
    // Saved first: later calls may change it. This runs on pool threads, where `strerror`'s
    // shared buffer is not safe, so the message comes from the category.
    int error = errno;
    if (!file) {
        if (error == ENOENT) {
            return std::nullopt;
        }
        fail(ErrorKind::Failed, "can't read {}: {}", path, std::generic_category().message(error));
    }
    const std::string bytes((std::istreambuf_iterator<char>(file)),
                            std::istreambuf_iterator<char>());
    error = errno;
    if (file.bad()) {
        fail(ErrorKind::Failed, "can't read {}: {}", path, std::generic_category().message(error));
    }
    return to_valid_utf8(bytes);
}

} // namespace lunebar::core
