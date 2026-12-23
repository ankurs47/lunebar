#include "lunebar/services/tray/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/services/arguments.hpp"
#include "lunebar/services/options.hpp"
#include "lunebar/services/tray/host.hpp"
#include "lunebar/services/tray/icons.hpp"

#include <format>
#include <unistd.h>

namespace lunebar::services::tray {

using contract::HostError;
using contract::Value;
using contract::ValueArray;

namespace {

constexpr std::string_view kTarget = "tray";

Follow follow_of(const Feeds& feeds) {
    return feeds.running("tray");
}

Value text(const std::optional<std::string>& value) {
    return value ? Value(*value) : Value();
}

Value item_value(const Item& item) {
    return Value::object({{"id", Value(item.id)},
                          {"sni_id", text(item.sni_id)},
                          {"title", text(item.title)},
                          {"icon", text(item.icon)},
                          {"status", Value(std::string(item.status))},
                          {"tooltip", text(item.tooltip)},
                          {"has_menu", Value(item.has_menu)},
                          {"menu_only", Value(item.menu_only)}});
}

Value entry_value(const MenuEntry& entry) {
    ValueArray children;
    for (const auto& child : entry.children) {
        children.push_back(entry_value(child));
    }
    return Value::object({{"id", Value(static_cast<std::int64_t>(entry.id))},
                          {"label", Value(entry.label)},
                          {"icon", text(entry.icon)},
                          {"enabled", Value(entry.enabled)},
                          {"separator", Value(entry.separator)},
                          {"toggle", entry.toggle ? Value(std::string(*entry.toggle)) : Value()},
                          {"checked", Value(entry.checked)},
                          {"submenu", Value(entry.submenu)},
                          {"children", Value::array(std::move(children))}});
}

std::vector<Value> values_of(const Snapshot& snapshot) {
    ValueArray items;
    for (const auto& item : snapshot.items) {
        items.push_back(item_value(item));
    }
    return {Value(snapshot.available), Value::array(std::move(items))};
}

// What a message names the method as.
std::string_view action_of(std::string_view method) {
    if (method == "menu_of") {
        return "menu";
    }
    return method.ends_with("_item")
               ? method.substr(0, method.size() - std::string_view("_item").size())
               : method;
}

std::string item_id(std::string_view method, std::span<const Value> args) {
    return id_argument("tray", action_of(method), args, 0);
}

// A scroll's step and whether it's vertical.
std::pair<int, bool> scroll_direction(const Value& direction) {
    const auto name = direction.as_str();
    if (name == "up") {
        return {-1, true};
    }
    if (name == "down") {
        return {1, true};
    }
    if (name == "left") {
        return {-1, false};
    }
    if (name == "right") {
        return {1, false};
    }
    throw HostError::invalid("tray: scroll: 'up', 'down', 'left' or 'right'");
}

std::optional<int> small_int(const Value& value) {
    const auto number = value.as_i64();
    if (!number || *number < INT32_MIN || *number > INT32_MAX) {
        return std::nullopt;
    }
    return static_cast<int>(*number);
}

// The request a sync item method makes.
Request request_of(std::string_view method, std::span<const Value> args) {
    if (method == "secondary_activate_item") {
        return Request::secondary_activate(item_id(method, args));
    }
    if (method == "scroll_item") {
        auto item = item_id(method, args);
        const auto [delta, vertical] = scroll_direction(args.size() > 1 ? args[1] : Value());
        return Request::scroll(std::move(item), delta, vertical);
    }
    if (method == "click_menu") {
        auto item = item_id(method, args);
        const auto entry = small_int(args.size() > 1 ? args[1] : Value());
        if (!entry) {
            throw HostError::invalid("tray: click_menu: an entry's id");
        }
        return Request::click_menu(std::move(item), *entry);
    }
    throw HostError::invalid(std::format("tray: no method '{}'", method));
}

core::Task<Value> activated(std::shared_ptr<Backend> backend, std::string item) {
    try {
        co_return Value(co_await backend->activate(std::move(item)));
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            throw;
        }
        throw action_failed("tray", "activate", error.what());
    }
}

// gcc 15 reports the coroutine's own handle as maybe uninitialized where the awaited task is
// resumed, and then fails with an internal compiler error on the warning; it is set first.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
core::Task<Value> menu_of(std::shared_ptr<Backend> backend, std::string item, int parent) {
    try {
        ValueArray entries;
        // Not in the range-for's range: gcc 15 fails with an internal compiler error there.
        const auto menu = co_await backend->menu(std::move(item), parent);
        for (const auto& entry : menu) {
            entries.push_back(entry_value(entry));
        }
        co_return Value::array(std::move(entries));
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            throw;
        }
        throw action_failed("tray", "menu", error.what());
    }
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

} // namespace

std::shared_ptr<TrayService> TrayService::make(core::Scheduler& scheduler,
                                               std::shared_ptr<Backend> backend) {
    const std::shared_ptr<TrayService> service(new TrayService(scheduler));
    service->backend_ = backend;
    service->backed_ = Backed<Snapshot, Follow>::make(scheduler, contract::services::tables::kTray,
                                                      std::move(backend), follow_of, values_of);
    service->always_on_ = service->backed_->feeds()->acquire("tray");
    return service;
}

void TrayService::use_backend(std::shared_ptr<Backend> backend) {
    backend_ = backend;
    backed_->use_backend(std::move(backend));
}

Value TrayService::call(std::string_view method, std::span<const Value> args) {
    auto request = request_of(method, args);
    requests_.spawn(backend_->send(std::move(request)),
                    [action = std::string(action_of(method))](const core::Error& error) {
                        core::log_warn(kTarget, "{}: {}", action, error.what());
                    });
    return {};
}

core::Task<Value> TrayService::call_async(std::string method, contract::ValueArray args,
                                          std::stop_token stop) {
    // A backend that answers at once (a fake) still answers on the next turn, so the caller can
    // drop the call before its answer.
    co_await core::sleep_for(scheduler_, std::chrono::milliseconds::zero(), std::move(stop));
    if (method == "activate_item") {
        co_return co_await activated(backend_, item_id(method, args));
    }
    if (method == "menu_of") {
        auto item = item_id(method, args);
        const auto parent =
            args.size() > 1 && !args[1].is_null() ? small_int(args[1]) : std::optional(0);
        if (!parent) {
            throw HostError::invalid("tray: menu: an entry's id, or nothing");
        }
        co_return co_await menu_of(backend_, std::move(item), *parent);
    }
    throw HostError::invalid(std::format("tray: no method '{}'", method));
}

ServiceSpec spec(core::Scheduler& scheduler, core::ThreadPool& pool,
                 std::function<bool(const std::string&)> in_theme) {
    return {
        .name = "tray",
        .options = {},
        .check = [](std::string_view, const Value&) -> std::expected<void, std::string> {
            return std::unexpected("not an option");
        },
        .lingers = true,
        .make = [&scheduler, &pool, in_theme = std::move(in_theme)]() -> std::shared_ptr<Service> {
            const auto root = icon_root();
            return TrayService::make(
                scheduler, Host::make(scheduler, pool, platform::dbus::Bus::session(),
                                      {.root = root,
                                       .folder = folder_of(root, static_cast<unsigned>(getpid()))},
                                      in_theme));
        }};
}

} // namespace lunebar::services::tray
