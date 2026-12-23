#pragma once

#include "lunebar/core/bar_plan.hpp"
#include "lunebar/ui/bars.hpp"

#include <gtkmm/application.h>
#include <gtkmm/widget.h>
#include <sigc++/scoped_connection.h>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::ui {

/// A window that has no content yet, and what the runtime needs to build it.
struct ContentRequest {
    std::string key;
    std::string bar;
    std::string output;
};

/// The open bar windows by key. A window whose options did not change survives a new set of
/// placements, so its exclusive zone never drops across a reload; the rest are made or taken down.
class BarWindows {
public:
    /// Told a window's key when the compositor closes its surface (its output went, or it was
    /// disabled). The window is still there: the owner takes it down with `close`, not from inside
    /// the call.
    using OnClosed = std::function<void(const std::string& key)>;

    BarWindows(Glib::RefPtr<Gtk::Application> app, OnClosed on_closed);
    ~BarWindows();

    BarWindows(const BarWindows&) = delete;
    BarWindows& operator=(const BarWindows&) = delete;

    /// What to do to go from the windows there are to `wanted`. The owner closes the windows that
    /// go (telling the content's owner first) and opens the new ones.
    [[nodiscard]] core::WindowPlan plan(const std::vector<core::Placement>& wanted) const;
    /// Opens a window for `placement`; one on an output that is gone opens nothing.
    void open(const core::Placement& placement);

    /// Takes the window under `key` down.
    void close(const std::string& key);
    /// Whether the window under `key` has content its owner built.
    [[nodiscard]] bool has_content(std::string_view key) const noexcept;
    /// Takes every window down.
    void close_all();

    /// Makes `content` the window's content; false when there is no window under `key`.
    bool set_content(std::string_view key, Gtk::Widget& content);
    /// The windows were emptied by their owner: they want content again.
    void forget_content() noexcept;
    [[nodiscard]] std::vector<ContentRequest> wanting_content() const;

    /// Whether any window hides while an output shows a fullscreen window.
    [[nodiscard]] bool hides_on_fullscreen() const noexcept;
    /// Maps the windows nothing hides and unmaps the rest: `hidden` keys, and those with
    /// `hide_on_fullscreen` on an output in `covered`. Yields the keys left unmapped, sorted.
    std::vector<std::string> show(const std::set<std::string>& hidden,
                                  const std::set<std::string>& covered);

    /// The windows there are: their keys, outputs and options.
    [[nodiscard]] std::vector<core::OpenWindow> open_windows() const;

    [[nodiscard]] bool empty() const noexcept { return windows_.empty(); }
    [[nodiscard]] const BarWindow* find(std::string_view key) const noexcept;

private:
    struct Entry {
        std::unique_ptr<BarWindow> window;
        // After the window: the connection goes first.
        sigc::scoped_connection closed;
    };

    Glib::RefPtr<Gtk::Application> app_;
    OnClosed on_closed_;
    std::map<std::string, Entry, std::less<>> windows_;
};

} // namespace lunebar::ui
