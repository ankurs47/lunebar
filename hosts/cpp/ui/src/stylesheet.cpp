#include "stylesheet.hpp"

#include "lunebar/core/css_imports.hpp"
#include "lunebar/core/log.hpp"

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

void apply_scheme(GtkCssProvider* provider, GdkDisplay* display) {
    constexpr const char* setting_name = "gtk-interface-color-scheme";
    constexpr const char* property_name = "prefers-color-scheme";
    // The display's own settings, as `Styles` watches: not the default display's.
    GtkSettings* settings = gtk_settings_get_for_display(display);
    GParamSpec* from =
        settings != nullptr
            ? g_object_class_find_property(G_OBJECT_GET_CLASS(settings), setting_name)
            : nullptr;
    if (from == nullptr ||
        g_object_class_find_property(G_OBJECT_GET_CLASS(provider), property_name) == nullptr) {
        return; // GTK before 4.20 has neither
    }
    GValue value = G_VALUE_INIT;
    g_value_init(&value, from->value_type);
    g_object_get_property(G_OBJECT(settings), setting_name, &value);
    g_object_set_property(G_OBJECT(provider), property_name, &value);
    g_value_unset(&value);
}

} // namespace

struct Stylesheet::ParseErrors {
    std::vector<ParseError> list;

    static void collect(GtkCssProvider* /*provider*/, GtkCssSection* section, GError* error,
                        gpointer self) {
        auto& errors = static_cast<ParseErrors*>(self)->list;
        std::optional<std::filesystem::path> file;
        if (GFile* where = gtk_css_section_get_file(section)) {
            if (char* path = g_file_get_path(where)) {
                file = path;
                g_free(path);
            }
        }
        // GTK counts lines from 0.
        const auto line =
            static_cast<std::size_t>(gtk_css_section_get_start_location(section)->lines) + 1;
        errors.push_back({.file = std::move(file), .line = line, .message = error->message});
    }
};

Stylesheet::Stylesheet(StyleSource source, guint priority, bool optional, GdkDisplay* display,
                       std::filesystem::path root, std::span<const contract::EmbeddedFile> embedded)
    : source_(std::move(source)), priority_(priority), optional_(optional), display_(display),
      root_(std::move(root)), embedded_(embedded) {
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
    GtkCssProvider* next = parse(parsed);
    log_errors(parsed.list);
    if (parsed.list.empty() || provider_ == nullptr) {
        unload();
        gtk_style_context_add_provider_for_display(display_, GTK_STYLE_PROVIDER(next), priority_);
        provider_ = next;
    } else {
        g_object_unref(next);
        core::log_warn("config", "{}: keeping the previous styles until it parses", name());
    }
    // After `unload`, which clears them: a first load applies even with errors.
    errors_ = located(parsed.list);
}

void Stylesheet::unload() {
    errors_.clear();
    if (provider_ != nullptr) {
        gtk_style_context_remove_provider_for_display(display_, GTK_STYLE_PROVIDER(provider_));
        g_object_unref(provider_);
        provider_ = nullptr;
    }
}

void Stylesheet::apply_color_scheme() {
    if (provider_ != nullptr) {
        apply_scheme(provider_, display_);
    }
}

bool Stylesheet::missing() const {
    std::error_code ignored;
    return optional_ && !source_.file.empty() && !std::filesystem::exists(source_.file, ignored);
}

// A new provider with the source parsed into it, and the errors on the way.
GtkCssProvider* Stylesheet::parse(ParseErrors& errors) const {
    GtkCssProvider* next = gtk_css_provider_new();
    apply_scheme(next, display_);
    const auto id =
        g_signal_connect(next, "parsing-error", G_CALLBACK(&ParseErrors::collect), &errors);
    if (source_.file.empty()) {
        const auto found =
            std::ranges::find(embedded_, source_.built_in, &contract::EmbeddedFile::path);
        const std::string text(found != embedded_.end() ? found->source : std::string_view());
        gtk_css_provider_load_from_string(next, text.c_str());
    } else {
        GFile* file = g_file_new_for_path(source_.file.c_str());
        gtk_css_provider_load_from_file(next, file);
        g_object_unref(file);
    }
    g_signal_handler_disconnect(next, id);
    return next;
}

void Stylesheet::log_errors(const std::vector<ParseError>& errors) const {
    for (const auto& error : errors) {
        core::log_error("config", "{}:{}: {}", file_name(error.file), error.line, error.message);
    }
}

std::vector<std::string> Stylesheet::located(const std::vector<ParseError>& errors) const {
    std::vector<std::string> out;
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
