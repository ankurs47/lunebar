#pragma once

#include "lunebar/core/task.hpp"
#include "lunebar/services/source.hpp"
#include "lunebar/services/tray/snapshot.hpp"

#include <string>
#include <vector>

namespace lunebar::services::tray {

/// What a bar asks of an item.
struct Request {
    enum class Type : unsigned char { Activate, SecondaryActivate, Scroll, ClickMenu };

    Type type = Type::Activate;
    std::string item;
    /// Steps, positive down or right.
    int delta = 0;
    bool vertical = true;
    /// The menu entry of a `ClickMenu`.
    int entry = 0;

    [[nodiscard]] static Request activate(std::string item) {
        return of(Type::Activate, std::move(item));
    }
    [[nodiscard]] static Request secondary_activate(std::string item) {
        return of(Type::SecondaryActivate, std::move(item));
    }
    [[nodiscard]] static Request scroll(std::string item, int delta, bool vertical) {
        auto request = of(Type::Scroll, std::move(item));
        request.delta = delta;
        request.vertical = vertical;
        return request;
    }
    [[nodiscard]] static Request click_menu(std::string item, int entry) {
        auto request = of(Type::ClickMenu, std::move(item));
        request.entry = entry;
        return request;
    }

    [[nodiscard]] bool operator==(const Request&) const = default;

private:
    [[nodiscard]] static Request of(Type type, std::string item) {
        Request request;
        request.type = type;
        request.item = std::move(item);
        return request;
    }
};

/// Whether the bar follows the tray: the host joins the bus while it does.
using Follow = bool;

/// What the tray reads its items from and sends them to. A request fails with a reason a person
/// can read.
class Backend : public Source<Snapshot, Follow> {
public:
    [[nodiscard]] virtual core::Task<void> send(Request request) = 0;
    /// Runs the item's primary action: false when it has none (libappindicator's items, whose
    /// clicks mean their menu).
    [[nodiscard]] virtual core::Task<bool> activate(std::string item) = 0;
    /// The entries under `parent` (0 for the whole menu) of the item's menu, after telling the app
    /// it's about to be shown.
    [[nodiscard]] virtual core::Task<std::vector<MenuEntry>> menu(std::string item, int parent) = 0;
};

} // namespace lunebar::services::tray
