#pragma once

// A tray backend for tests and `lunebar --test`: the test sets the items and their menus, and reads
// back the requests sent. An item set as inert has no primary action, as libappindicator's apps
// haven't.

#include "lunebar/services/source.hpp"
#include "lunebar/services/tray/backend.hpp"

#include <map>
#include <string>
#include <vector>

namespace lunebar::services::tray {

/// A request as text, as a test reads it: `Scroll { item: "a", delta: 1, vertical: true }`.
[[nodiscard]] std::string describe(const Request& request);

class FakeBackend final : public FakeSource<Backend, Snapshot, Follow, Request> {
public:
    /// Each item's menu, by item id.
    void set_menus(std::map<std::string, std::vector<MenuEntry>> menus) {
        menus_ = std::move(menus);
    }
    /// The items that have no primary action.
    void set_inert(std::vector<std::string> ids) { inert_ = std::move(ids); }

    [[nodiscard]] core::Task<void> send(Request request) override;
    [[nodiscard]] core::Task<bool> activate(std::string item) override;
    [[nodiscard]] core::Task<std::vector<MenuEntry>> menu(std::string item, int parent) override;

private:
    std::map<std::string, std::vector<MenuEntry>> menus_;
    std::vector<std::string> inert_;
};

} // namespace lunebar::services::tray
