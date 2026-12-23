#include "lunebar/ui/bar_windows.hpp"

#include "lunebar/core/log.hpp"

#include <algorithm>
#include <ranges>

namespace lunebar::ui {

BarWindows::BarWindows(Glib::RefPtr<Gtk::Application> app, OnClosed on_closed)
    : app_(std::move(app)), on_closed_(std::move(on_closed)) {
}

BarWindows::~BarWindows() {
    close_all();
}

const BarWindow* BarWindows::find(std::string_view key) const noexcept {
    const auto found = windows_.find(key);
    return found == windows_.end() ? nullptr : found->second.window.get();
}

std::vector<core::OpenWindow> BarWindows::open_windows() const {
    std::vector<core::OpenWindow> open;
    for (const auto& [key, entry] : windows_) {
        open.push_back({key, entry.window->output(), entry.window->options()});
    }
    return open;
}

std::vector<std::string> BarWindows::place(const std::vector<core::Placement>& wanted) {
    const auto plan = core::plan_windows(open_windows(), wanted);
    std::vector<std::string> unbuilt;
    for (const auto& key : plan.remove) {
        if (close(key)) {
            unbuilt.push_back(key);
        }
    }
    for (const auto& placement : plan.create) {
        open(placement);
    }
    return unbuilt;
}

void BarWindows::open(const core::Placement& placement) {
    const auto monitor = find_monitor(placement.output);
    if (!monitor) {
        return;
    }
    core::log_debug("bars", "bar {} on {}", placement.window.name, placement.output);
    Entry entry{std::make_unique<BarWindow>(app_, placement, monitor), {}};
    // The compositor's close: a handler that destroyed its own window would free it mid-signal.
    entry.closed = entry.window->window().signal_close_request().connect(
        [this, key = placement.key] {
            on_closed_(key);
            return true;
        },
        false);
    windows_.insert_or_assign(placement.key, std::move(entry));
}

bool BarWindows::close(const std::string& key) {
    const auto found = windows_.find(key);
    if (found == windows_.end()) {
        return false;
    }
    const bool had_content = found->second.window->has_content();
    windows_.erase(found);
    return had_content;
}

void BarWindows::close_all() {
    windows_.clear();
}

bool BarWindows::set_content(std::string_view key, Gtk::Widget& content) {
    const auto found = windows_.find(key);
    if (found == windows_.end()) {
        return false;
    }
    found->second.window->set_content(&content);
    return true;
}

void BarWindows::forget_content() noexcept {
    for (auto& entry : std::views::values(windows_)) {
        entry.window->set_content(nullptr);
    }
}

std::vector<ContentRequest> BarWindows::wanting_content() const {
    std::vector<ContentRequest> wanting;
    for (const auto& [key, entry] : windows_) {
        if (!entry.window->has_content()) {
            wanting.push_back({key, entry.window->options().name, entry.window->output()});
        }
    }
    return wanting;
}

bool BarWindows::hides_on_fullscreen() const noexcept {
    return std::ranges::any_of(std::views::values(windows_), [](const Entry& entry) {
        return entry.window->options().hide_on_fullscreen;
    });
}

std::vector<std::string> BarWindows::show(const std::set<std::string>& hidden,
                                          const std::set<std::string>& covered) {
    std::vector<std::string> unmapped;
    for (const auto& [key, entry] : windows_) {
        BarWindow& window = *entry.window;
        const bool is_covered =
            window.options().hide_on_fullscreen && covered.contains(window.output());
        const bool wanted = !is_covered && !hidden.contains(key);
        window.show(wanted);
        if (!wanted) {
            unmapped.push_back(key);
        }
    }
    return unmapped;
}

} // namespace lunebar::ui
