#pragma once

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace lunebar::testing {

/// A folder of the test's own, removed with it: a fake `/sys`, or any tree of files.
class TempDir {
public:
    TempDir() {
        auto pattern = (std::filesystem::temp_directory_path() / "lunebar-test-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) {
            throw std::runtime_error("no temporary folder");
        }
        path_ = pattern;
    }
    ~TempDir() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

    /// Writes `text` to `relative`, making the folders above it.
    void write(const std::filesystem::path& relative, const std::string& text) const {
        const auto file = path_ / relative;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file) << text;
    }

    /// Makes `relative` a symbolic link to `target`, which is made as a folder when it is missing.
    void link(const std::filesystem::path& relative, const std::filesystem::path& target) const {
        const auto from = path_ / relative;
        std::filesystem::create_directories(from.parent_path());
        std::filesystem::create_directories(path_ / target);
        std::filesystem::create_directory_symlink(path_ / target, from);
    }

private:
    std::filesystem::path path_;
};

} // namespace lunebar::testing
