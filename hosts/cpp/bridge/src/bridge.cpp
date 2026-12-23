#include "lunebar/bridge/bridge.hpp"

#include "lunebar/bridge/ipc.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/assert.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/core/lookup.hpp"

#include "core_handlers.hpp"
#include "dbus_handlers.hpp"
#include "geometry_handlers.hpp"
#include "icon_handlers.hpp"
#include "io_handlers.hpp"
#include "resources.hpp"
#include "service_handlers.hpp"
#include "time_handlers.hpp"
#include "widget_handlers.hpp"
#include "widget_resource.hpp"

#include <format>
#include <utility>

namespace lunebar::bridge {

namespace {

using contract::Delivery;
using contract::Uncaught;

void report_uncaught(Uncaught what, const contract::JsError& error) {
    core::log_error("config", "{}: {}", contract::describe(what), error.describe());
}

} // namespace

Bridge::Bridge(Options options) : options_(std::move(options)) {
}

std::shared_ptr<Bridge> Bridge::start(Options options) {
    LUNEBAR_PRE(static_cast<bool>(options.make_engine), "Options::make_engine is required");
    LUNEBAR_PRE(static_cast<bool>(options.on_exit), "Options::on_exit is required");
    std::shared_ptr<Bridge> bridge(new Bridge(std::move(options)));
    bridge->install_host_functions();
    bridge->engine_ = bridge->options_.make_engine(*bridge->host_);
    LUNEBAR_PRE(bridge->engine_ != nullptr, "make_engine returned no engine");
    return bridge;
}

std::size_t Bridge::waiting_app_icons() const {
    return icon_handlers_ ? icon_handlers_->waiting_count() : 0;
}

std::vector<std::string> Bridge::module_files() const {
    std::vector<std::string> files{(config_dir() / "init.js").string()};
    for (const auto& path : host_->modules().loaded()) {
        core::push_unique(files, path);
    }
    for (const auto& path : tracked_) {
        core::push_unique(files, path);
    }
    return files;
}

void Bridge::install_host_functions() {
    host_ = std::make_unique<contract::EngineHost>(contract::ModuleLoader(options_.files),
                                                   report_uncaught);
    core_handlers_ = std::make_unique<CoreHandlers>(*this);
    Registrar registrar(*this);
    contract::bindings::core::register_handlers(registrar, *core_handlers_);
    dbus_handlers_ = std::make_unique<DbusHandlers>(*this);
    contract::bindings::dbus::register_handlers(registrar, *dbus_handlers_);
    geometry_handlers_ = std::make_unique<GeometryHandlers>(*this);
    contract::bindings::geometry::register_handlers(registrar, *geometry_handlers_);
    icon_handlers_ = std::make_unique<IconHandlers>(*this);
    contract::bindings::icons::register_handlers(registrar, *icon_handlers_);
    io_handlers_ = std::make_unique<IoHandlers>(*this);
    contract::bindings::io::register_handlers(registrar, *io_handlers_);
    ipc_handlers_ = std::make_unique<IpcHandlers>(options_.scheduler);
    contract::bindings::ipc::register_handlers(registrar, *ipc_handlers_);
    service_handlers_ = std::make_unique<ServiceHandlers>(*this);
    contract::bindings::services::register_handlers(registrar, *service_handlers_);
    time_handlers_ = std::make_unique<TimeHandlers>(*this);
    contract::bindings::time::register_handlers(registrar, *time_handlers_);
    widget_handlers_ = std::make_unique<WidgetHandlers>(*this);
    contract::bindings::widgets::register_handlers(registrar, *widget_handlers_);
    if (options_.register_functions) {
        options_.register_functions(registrar);
    }
}

Bridge::~Bridge() {
    LUNEBAR_PRE(!(host_ != nullptr && host_->is_running()),
                "a bridge is destroyed while JS is running; defer it with Scheduler::post");
    const auto engine = std::exchange(engine_, nullptr);
    if (engine) {
        engine->shutdown();
    }
    handles_.clear();
}

void Bridge::require_running(std::string_view function) const {
    if (is_shut_down()) {
        throw contract::HostError::failed(std::format("{}: the runtime has shut down", function));
    }
}

std::expected<void, contract::JsError> Bridge::import(std::string_view specifier) {
    if (!engine_) {
        return std::unexpected(contract::JsError::plain("the runtime has shut down"));
    }
    return engine_->import(specifier);
}

void Bridge::deliver(Delivery delivery) {
    if (!engine_) {
        return;
    }
    if (host_->is_running()) {
        host_->queue(std::move(delivery));
    } else {
        engine_->dispatch(std::move(delivery));
    }
}

void Bridge::shutdown() {
    auto engine = std::exchange(engine_, nullptr);
    if (!engine) {
        return;
    }
    engine->shutdown();
    ipc_handlers_->abandon();
    handles_.clear();
    if (host_->is_running()) {
        // JS is still on the stack: the engine goes after it, and what JS makes meanwhile with it.
        options_.scheduler.post(
            [self = shared_from_this(), engine = std::move(engine)] { self->handles_.clear(); });
    }
}

Gtk::Widget* Bridge::find_widget(contract::HandleId id) const {
    const auto* resource = handles_.get_as<WidgetResource>(id);
    return resource != nullptr ? &resource->widget() : nullptr;
}

Gtk::Widget& Bridge::widget(contract::HandleId id) const {
    if (auto* const found = find_widget(id)) {
        return *found;
    }
    throw contract::HostError::invalid(std::format("no widget {}", id));
}

contract::HandleId Bridge::add_widget(Glib::RefPtr<Gtk::Widget> widget) {
    return handles_.insert(std::make_unique<WidgetResource>(std::move(widget)));
}

std::stop_token Bridge::token_stop(contract::Token id) const {
    if (id == 0) {
        return {};
    }
    if (const auto* token = handles_.get_as<TokenResource>(id)) {
        return token->stop_token();
    }
    std::stop_source freed;
    freed.request_stop();
    return freed.get_token();
}

void Bridge::retire(contract::HandleId id) {
    if (auto handle = handles_.take(id)) {
        options_.scheduler.post([handle = std::move(handle)] {});
    }
}

void Bridge::report(contract::HandleId id, contract::CallbackId callback, std::string_view kind,
                    contract::Value payload) {
    if (ends_subscription(kind)) {
        retire(id);
    }
    deliver({callback, std::string(kind), std::move(payload)});
}

} // namespace lunebar::bridge
