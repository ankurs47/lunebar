#include "tray_fake.hpp"

#include "lunebar/services/tray/service.hpp"

#include "fake_fields.hpp"

#include <array>
#include <cstdint>

namespace lunebar::app {

using contract::Value;
using namespace services::tray;

namespace {

constexpr std::array<std::string_view, 3> kStatuses{"active", "passive", "attention"};
constexpr std::array<std::string_view, 2> kToggles{"check", "radio"};

Item item_of(const Value& value) {
    Item item;
    item.id = text(value, "id").value_or("");
    item.sni_id = text(value, "sni_id");
    item.title = text(value, "title");
    item.icon = text(value, "icon");
    item.status = known(value.get("status"), kStatuses, "active");
    item.tooltip = text(value, "tooltip");
    item.has_menu = value.get("has_menu").as_bool().value_or(false);
    item.menu_only = value.get("menu_only").as_bool().value_or(false);
    return item;
}

std::vector<MenuEntry> entries_of(const Value& list);

MenuEntry entry_of(const Value& value) {
    MenuEntry entry;
    entry.id = static_cast<int>(value.get("id").as_i64().value_or(0));
    entry.label = text(value, "label").value_or("");
    entry.icon = text(value, "icon");
    entry.enabled = value.get("enabled").as_bool().value_or(true);
    entry.separator = value.get("separator").as_bool().value_or(false);
    if (text(value, "toggle")) {
        const auto toggle = known(value.get("toggle"), kToggles, "");
        if (!toggle.empty()) {
            entry.toggle = toggle;
        }
    }
    entry.checked = value.get("checked").as_bool().value_or(false);
    entry.children = entries_of(value.get("children"));
    entry.submenu = value.get("submenu").as_bool().value_or(!entry.children.empty());
    return entry;
}

std::vector<MenuEntry> entries_of(const Value& list) {
    std::vector<MenuEntry> entries;
    for (const auto& each : list.items()) {
        entries.push_back(entry_of(each));
    }
    return entries;
}

} // namespace

Snapshot tray_snapshot_of(const Value& value) {
    Snapshot snapshot;
    snapshot.available = value.get("available").as_bool().value_or(true);
    for (const auto& item : value.get("items").items()) {
        snapshot.items.push_back(item_of(item));
    }
    return snapshot;
}

void TrayFake::set(const Value& snapshot) {
    std::map<std::string, std::vector<MenuEntry>> menus;
    if (const auto* const given = snapshot.get("menus").as_object()) {
        for (const auto& [id, entries] : *given) {
            menus.emplace(id, entries_of(entries));
        }
    }
    std::vector<std::string> inert;
    for (const auto& item : snapshot.get("items").items()) {
        if (item.get("activates").as_bool() == false) {
            inert.push_back(text(item, "id").value_or(""));
        }
    }
    fake_->set_menus(std::move(menus));
    fake_->set_inert(std::move(inert));
    fake_->set(tray_snapshot_of(snapshot));
    if (!std::exchange(installed_, true)) {
        registry_.typed<TrayService>("tray")->use_backend(fake_);
    }
}

Value TrayFake::take_requests() {
    contract::ValueArray requests;
    for (const auto& request : fake_->take_requests()) {
        requests.emplace_back(describe(request));
    }
    return Value::array(std::move(requests));
}

Value TrayFake::following() {
    return Value(fake_->following());
}

} // namespace lunebar::app
