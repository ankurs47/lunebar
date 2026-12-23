#pragma once

#include "lunebar/contract/module_loader.hpp"
#include "lunebar/core/files.hpp"

#include <gdkmm/display.h>
#include <sigc++/scoped_connection.h>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::ui {

class Stylesheet;

/// Lunebar's CSS on the display, lowest first: the base stylesheet, the default theme's palette,
/// the theme, and the config folder's `style.css`, each in a provider of its own above gtk.css,
/// all following the system's colour scheme. A file changing, or one it imports, reloads it in
/// place; a new theme swaps the theme's provider.
class Styles {
public:
    /// Told the sheets' parse errors whenever they change; empty once all parse.
    using OnErrors = std::move_only_function<void(const std::vector<std::string>&)>;

    /// The base, the palette and `style.css`, before any bar appears, so bars first show styled.
    Styles(Glib::RefPtr<Gdk::Display> display, std::filesystem::path config_dir,
           std::span<const contract::EmbeddedFile> embedded, core::FileWatcher& watcher,
           OnErrors on_errors);
    ~Styles();

    Styles(const Styles&) = delete;
    Styles& operator=(const Styles&) = delete;

    /// The running config's theme, and whether the base stylesheet goes under it. An unknown
    /// theme is logged and keeps the current one.
    void configure(std::string_view theme, bool base_style);

private:
    struct Sheets;

    void reload(std::filesystem::path changed);
    void watch_files();
    void report_errors();
    void follow_color_scheme();
    void set_base(bool wanted);
    void set_theme(std::string_view name);

    Glib::RefPtr<Gdk::Display> display_;
    std::filesystem::path config_dir_;
    std::span<const contract::EmbeddedFile> embedded_;
    core::FileWatcher& watcher_;
    OnErrors on_errors_;
    std::unique_ptr<Sheets> sheets_;
    std::vector<std::string> reported_;
    sigc::scoped_connection scheme_connection_;
    // Last: a watch's callback uses the rest, so the watches go first.
    std::map<std::filesystem::path, std::unique_ptr<core::FileWatch>> watches_;
};

} // namespace lunebar::ui
