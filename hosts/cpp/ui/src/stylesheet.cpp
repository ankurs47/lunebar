#include "stylesheet.hpp"

#include "lunebar/core/css_imports.hpp"
#include "lunebar/core/log.hpp"

#include <sigc++/scoped_connection.h>

#include <algorithm>
#include <format>

namespace lunebar::ui {

namespace {

// `path` relative to `root` when it is inside it (`widgets.css`), else as it is.
std::string shown_path(const std::filesystem::path& path, const std::filesystem::path& root) {
    const auto relative = path.lexically_relative(root);
    const bool inside = !relative.empty() && *relative.begin() != "..";
    return (inside ? relative : path).string();
}

constexpr const char* kSchemeSetting = "gtk-interface-color-scheme";
constexpr const char* kSchemeProperty = "prefers-color-scheme";

// Both are GTK 4.20's, and gtkmm wraps them only from then on: found by name, so older GTK still
// runs without them.
const GParamSpec* scheme_spec(const Glib::RefPtr<Gtk::Settings>& settings) {
    return settings
               ? g_object_class_find_property(G_OBJECT_GET_CLASS(settings->gobj()), kSchemeSetting)
               : nullptr;
}

void apply_scheme(Gtk::CssProvider& provider, const Glib::RefPtr<Gdk::Display>& display) {
    // The display's own settings, as `Styles` watches: not the default display's.
    const auto settings = Gtk::Settings::get_for_display(display);
    const GParamSpec* const from = scheme_spec(settings);
    if (from == nullptr || g_object_class_find_property(G_OBJECT_GET_CLASS(provider.gobj()),
                                                        kSchemeProperty) == nullptr) {
        return;
    }
    Glib::ValueBase value;
    value.init(G_PARAM_SPEC_VALUE_TYPE(from));
    settings->get_property_value(kSchemeSetting, value);
    provider.set_property_value(kSchemeProperty, value);
}

} // namespace

bool follows_color_scheme(const Glib::RefPtr<Gtk::Settings>& settings) {
    return scheme_spec(settings) != nullptr;
}

struct Stylesheet::ParseErrors {
    std::vector<ParseError> list;
    sigc::scoped_connection connection;

    void listen(Gtk::CssProvider& provider) {
        connection = provider.signal_parsing_error().connect(
            [this](const Glib::RefPtr<const Gtk::CssSection>& section, const Glib::Error& error) {
                std::optional<std::filesystem::path> file;
                if (const auto where = section->get_file()) {
                    if (const auto path = where->get_path(); !path.empty()) {
                        file = path;
                    }
                }
                // GTK counts lines from 0.
                list.push_back({.file = std::move(file),
                                .line = section->get_start_location().get_lines() + 1,
                                .message = error.what()});
            });
    }
};

Stylesheet::Stylesheet(StyleSource source, unsigned priority, bool optional,
                       Glib::RefPtr<Gdk::Display> display, std::filesystem::path root,
                       std::span<const contract::EmbeddedFile> embedded)
    : source_(std::move(source)), priority_(priority), optional_(optional),
      display_(std::move(display)), root_(std::move(root)), embedded_(embedded) {
}

Stylesheet::~Stylesheet() {
    unload();
}

void Stylesheet::load() {
    files_.clear();
    if (!source_.file.empty()) {
        files_ = core::css_import_closure(source_.file);
    }
    if (missing()) {
        unload();
        return;
    }
    ParseErrors parsed;
    auto next = parse(parsed);
    log_errors(parsed.list);
    if (parsed.list.empty() || !provider_) {
        unload();
        Gtk::StyleProvider::add_provider_for_display(display_, next, priority_);
        provider_ = std::move(next);
    } else {
        core::log_warn("config", "{}: keeping the previous styles until it parses", name());
    }
    // After `unload`, which clears them: a first load applies even with errors.
    errors_ = located(parsed.list);
}

void Stylesheet::unload() {
    errors_.clear();
    if (provider_) {
        Gtk::StyleProvider::remove_provider_for_display(display_, provider_);
        provider_.reset();
    }
}

void Stylesheet::apply_color_scheme() {
    if (provider_) {
        apply_scheme(*provider_, display_);
    }
}

bool Stylesheet::missing() const {
    std::error_code ignored;
    return optional_ && !source_.file.empty() && !std::filesystem::exists(source_.file, ignored);
}

// A new provider with the source parsed into it, and the errors on the way.
Glib::RefPtr<Gtk::CssProvider> Stylesheet::parse(ParseErrors& errors) const {
    auto next = Gtk::CssProvider::create();
    apply_scheme(*next, display_);
    errors.listen(*next);
    if (source_.file.empty()) {
        const auto found =
            std::ranges::find(embedded_, source_.built_in, &contract::EmbeddedFile::path);
        next->load_from_string(std::string(found != embedded_.end() ? found->source : ""));
    } else {
        next->load_from_path(source_.file.string());
    }
    errors.connection.disconnect();
    return next;
}

void Stylesheet::log_errors(const std::vector<ParseError>& errors) const {
    for (const auto& error : errors) {
        core::log_error("config", "{}:{}: {}", file_name(error.file), error.line, error.message);
    }
}

std::vector<std::string> Stylesheet::located(const std::vector<ParseError>& errors) const {
    std::vector<std::string> out;
    out.reserve(errors.size());
    for (const auto& error : errors) {
        out.push_back(std::format("{}:{}: {}", file_name(error.file), error.line, error.message));
    }
    return out;
}

// The file an error is in, as shown: where GTK says, else this sheet's.
std::string Stylesheet::file_name(const std::optional<std::filesystem::path>& file) const {
    return file ? shown_path(*file, root_) : name();
}

std::string Stylesheet::name() const {
    return source_.file.empty() ? "builtin/" + source_.built_in : shown_path(source_.file, root_);
}

} // namespace lunebar::ui
