#include "lunebar/ui/styles.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"

#include "stylesheet.hpp"

#include <gtk/gtk.h>

#include <algorithm>
#include <format>
#include <set>

namespace lunebar::ui {

namespace {

constexpr unsigned kUser = GTK_STYLE_PROVIDER_PRIORITY_USER; // gtkmm has no name for it
constexpr std::string_view kBase = "data/style/base.css";
constexpr unsigned kBasePriority = kUser + 1;
constexpr std::string_view kPalette = "data/themes/default/theme.css";
constexpr unsigned kPalettePriority = kUser + 2;
constexpr unsigned kThemePriority = kUser + 3;
constexpr unsigned kUserPriority = kUser + 4;

bool has_embedded(std::span<const contract::EmbeddedFile> files, std::string_view path) {
    return std::ranges::any_of(files, [path](const auto& file) { return file.path == path; });
}

StyleSource built_in(std::string_view name) {
    return {.built_in = std::string(name), .file = {}};
}

// The theme's own source: the config folder's `themes/<name>/theme.css`, else a built-in one.
// Logs and answers nothing for a name that is neither.
std::optional<StyleSource> theme_source(const std::filesystem::path& config_dir,
                                        std::span<const contract::EmbeddedFile> embedded,
                                        std::string_view name) {
    const auto user_file = config_dir / "themes" / name / "theme.css";
    std::error_code ignored;
    if (std::filesystem::exists(user_file, ignored)) {
        return StyleSource{.built_in = {}, .file = user_file};
    }
    if (const auto built = std::format("data/themes/{}/theme.css", name);
        has_embedded(embedded, built)) {
        return built_in(built);
    }
    core::log_error("config",
                    "theme '{}': no themes/{}/theme.css in the config folder, and no built-in "
                    "theme of that name",
                    name, name);
    return std::nullopt;
}

} // namespace

struct Styles::Sheets {
    std::unique_ptr<Stylesheet> base;
    std::unique_ptr<Stylesheet> palette;
    std::unique_ptr<Stylesheet> theme;
    std::unique_ptr<Stylesheet> user;

    [[nodiscard]] std::vector<Stylesheet*> all() const {
        std::vector<Stylesheet*> sheets;
        for (const auto* sheet : {&base, &palette, &theme, &user}) {
            if (*sheet) {
                sheets.push_back(sheet->get());
            }
        }
        return sheets;
    }
};

Styles::Styles(Glib::RefPtr<Gdk::Display> display, std::filesystem::path config_dir,
               std::span<const contract::EmbeddedFile> embedded, core::FileWatcher& watcher,
               OnErrors on_errors)
    : display_(std::move(display)), config_dir_(std::move(config_dir)), embedded_(embedded),
      watcher_(watcher), on_errors_(std::move(on_errors)), sheets_(std::make_unique<Sheets>()) {
    const auto make = [&](StyleSource source, unsigned priority, bool optional) {
        return std::make_unique<Stylesheet>(std::move(source), priority, optional, display_,
                                            config_dir_, embedded_);
    };
    sheets_->base = make(built_in(kBase), kBasePriority, false);
    sheets_->palette = make(built_in(kPalette), kPalettePriority, false);
    sheets_->user = make({.built_in = {}, .file = config_dir_ / "style.css"}, kUserPriority, true);
    for (auto* sheet : sheets_->all()) {
        sheet->load();
    }
    watch_files();
    report_errors();
    // Last: a handler on GTK's settings holds `this`, and a constructor that throws earlier
    // never runs the destructor that removes it.
    follow_color_scheme();
}

Styles::~Styles() = default; // here, where `Sheets` is complete

void Styles::configure(std::string_view theme, bool base_style) {
    set_base(base_style);
    set_theme(theme);
    watch_files();
    report_errors();
}

void Styles::set_base(bool wanted) {
    if (sheets_->base && !wanted) {
        sheets_->base.reset();
    } else if (!sheets_->base && wanted) {
        sheets_->base = std::make_unique<Stylesheet>(built_in(kBase), kBasePriority, false,
                                                     display_, config_dir_, embedded_);
        sheets_->base->load();
    }
}

// The theme's stylesheet over the palette; none for the built-in default, which the palette
// already is. An unknown theme keeps the current one.
void Styles::set_theme(std::string_view name) {
    auto source = theme_source(config_dir_, embedded_, name);
    if (!source) {
        return;
    }
    const bool none = *source == built_in(kPalette);
    if (sheets_->theme ? (!none && sheets_->theme->source() == *source) : none) {
        return;
    }
    sheets_->theme.reset();
    if (!none) {
        sheets_->theme = std::make_unique<Stylesheet>(std::move(*source), kThemePriority, false,
                                                      display_, config_dir_, embedded_);
        sheets_->theme->load();
    }
}

void Styles::follow_color_scheme() {
    const auto settings = Gtk::Settings::get_for_display(display_);
    if (!follows_color_scheme(settings)) {
        return;
    }
    scheme_connection_ = settings->connect_property_changed("gtk-interface-color-scheme", [this] {
        for (auto* sheet : sheets_->all()) {
            sheet->apply_color_scheme();
        }
    });
}

// What the sheets read now, each file watched once; watches of files no sheet reads any more go.
void Styles::watch_files() {
    std::set<std::filesystem::path> wanted;
    for (const auto* sheet : sheets_->all()) {
        wanted.insert(sheet->files().begin(), sheet->files().end());
    }
    std::erase_if(watches_, [&wanted](const auto& watch) { return !wanted.contains(watch.first); });
    for (const auto& path : wanted) {
        if (watches_.contains(path)) {
            continue;
        }
        try {
            watches_.emplace(path, watcher_.watch(path.string(), [this, path] { reload(path); }));
        } catch (const core::Error& error) {
            core::log_warn("config", "cannot watch {}: {}", path.string(), error.what());
        }
    }
}

void Styles::report_errors() {
    std::vector<std::string> errors;
    for (const auto* sheet : sheets_->all()) {
        errors.insert(errors.end(), sheet->errors().begin(), sheet->errors().end());
    }
    if (errors != reported_) {
        reported_ = errors;
        if (on_errors_) {
            on_errors_(errors);
        }
    }
}

// Reloads each stylesheet that depends on `changed`, then watches what they import now. By value:
// the caller's own copy lives in the watch's callback, and `watch_files` may drop that watch.
void Styles::reload(std::filesystem::path changed) { // NOLINT(performance-unnecessary-value-param)
    for (auto* sheet : sheets_->all()) {
        if (std::ranges::contains(sheet->files(), changed)) {
            sheet->load();
        }
    }
    watch_files();
    report_errors();
}

} // namespace lunebar::ui
