#pragma once

#include "lunebar/contract/module_loader.hpp"

#include <gtk/gtk.h>

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::ui {

/// Where a stylesheet comes from: a file in the binary by its embedded name, or a file on disk.
struct StyleSource {
    std::string built_in;
    std::filesystem::path file;

    bool operator==(const StyleSource&) const = default;
};

/// One CSS source in a GTK provider of its own, reloaded atomically: a reload that does not parse
/// keeps the previous provider. The first load applies even with errors, as there is nothing to
/// keep. Errors are logged at their file and line.
class Stylesheet {
public:
    /// `optional`: a missing file applies nothing until it is created (`style.css`). Paths in
    /// errors are shown relative to `root`.
    Stylesheet(StyleSource source, guint priority, bool optional, GdkDisplay* display,
               std::filesystem::path root, std::span<const contract::EmbeddedFile> embedded);
    ~Stylesheet();

    Stylesheet(const Stylesheet&) = delete;
    Stylesheet& operator=(const Stylesheet&) = delete;
    Stylesheet(Stylesheet&&) = delete;
    Stylesheet& operator=(Stylesheet&&) = delete;

    void load();
    void unload();
    /// GTK applies the system colour scheme only to its own providers; `Styles` reapplies it when
    /// the setting changes.
    void apply_color_scheme();

    [[nodiscard]] const StyleSource& source() const noexcept { return source_; }
    /// The last load's errors, as `file:line: message`.
    [[nodiscard]] const std::vector<std::string>& errors() const noexcept { return errors_; }
    /// Every file whose change should reload this one: itself and what it imports, as of the last
    /// load.
    [[nodiscard]] const std::vector<std::filesystem::path>& files() const noexcept {
        return files_;
    }
    [[nodiscard]] bool loaded() const noexcept { return provider_ != nullptr; }

private:
    struct ParseError {
        std::optional<std::filesystem::path> file;
        std::size_t line;
        std::string message;
    };

    struct ParseErrors;

    [[nodiscard]] GtkCssProvider* parse(ParseErrors& errors) const;
    [[nodiscard]] bool missing() const;
    void log_errors(const std::vector<ParseError>& errors) const;
    [[nodiscard]] std::vector<std::string> located(const std::vector<ParseError>& errors) const;
    [[nodiscard]] std::string file_name(const std::optional<std::filesystem::path>& file) const;
    [[nodiscard]] std::string name() const;

    StyleSource source_;
    guint priority_;
    bool optional_;
    GdkDisplay* display_;
    std::filesystem::path root_;
    std::span<const contract::EmbeddedFile> embedded_;
    GtkCssProvider* provider_ = nullptr;
    std::vector<std::string> errors_;
    std::vector<std::filesystem::path> files_;
};

} // namespace lunebar::ui
