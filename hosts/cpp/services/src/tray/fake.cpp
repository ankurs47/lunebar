#include "lunebar/services/tray/fake.hpp"

#include "lunebar/core/error.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace lunebar::services::tray {

namespace {

// The entries under `parent`: the root's for 0.
const std::vector<MenuEntry>* under(const std::vector<MenuEntry>& entries, int parent) {
    for (const auto& entry : entries) {
        if (entry.id == parent) {
            return &entry.children;
        }
        if (const auto* const found = under(entry.children, parent)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

std::string describe(const Request& request) {
    switch (request.type) {
    case Request::Type::Activate:
        return std::format("Activate(\"{}\")", request.item);
    case Request::Type::SecondaryActivate:
        return std::format("SecondaryActivate(\"{}\")", request.item);
    case Request::Type::Scroll:
        return std::format("Scroll {{ item: \"{}\", delta: {}, vertical: {} }}", request.item,
                           request.delta, request.vertical);
    case Request::Type::ClickMenu:
        return std::format("ClickMenu {{ item: \"{}\", entry: {} }}", request.item, request.entry);
    }
    std::unreachable();
}

core::Task<void> FakeBackend::send(Request request) {
    record(std::move(request));
    co_return;
}

core::Task<bool> FakeBackend::activate(std::string item) {
    const bool has_action = std::ranges::find(inert_, item) == inert_.end();
    record(Request::activate(std::move(item)));
    co_return has_action;
}

core::Task<std::vector<MenuEntry>> FakeBackend::menu(std::string item, int parent) {
    const auto found = menus_.find(item);
    if (found == menus_.end()) {
        throw core::Error::failed("it has no menu");
    }
    if (parent == 0) {
        co_return found->second;
    }
    const auto* const children = under(found->second, parent);
    co_return children != nullptr ? *children : std::vector<MenuEntry>{};
}

} // namespace lunebar::services::tray
