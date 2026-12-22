#pragma once

#include <gtkmm/centerbox.h>
#include <gtkmm/window.h>

#include <array>
#include <string>

namespace lunebar::ui {

struct BarWindowOptions {
    std::string name = "main";
    std::string namespace_name = "lunebar";
    bool bottom = false;
    bool exclusive = true;
    int height = 32;
    std::array<int, 4> margin = {0, 0, 0, 0};
};

/// Top-level Wayland layer-shell bar window backed by `Gtk::Window` and `gtk4-layer-shell`.
class BarWindow : public Gtk::Window {
public:
    explicit BarWindow(const BarWindowOptions& options = {});
    ~BarWindow() override = default;

    [[nodiscard]] Gtk::CenterBox& content_box() noexcept { return box_; }

private:
    Gtk::CenterBox box_;
};

} // namespace lunebar::ui
