#include "lunebar/bridge/bridge.hpp"

#include "lunebar/core/assert.hpp"
#include "lunebar/core/log.hpp"

#include "core_handlers.hpp"
#include "functions.hpp"
#include "resources.hpp"

#include <utility>

namespace lunebar::bridge {

namespace {

using contract::Delivery;
using contract::Uncaught;

void report_uncaught(Uncaught what, contract::JsError error) {
    core::log_error("config", "{}: {}", contract::describe(what), error.describe());
}

} // namespace

Bridge::Bridge(Options options) : options_(std::move(options)) {
}

std::shared_ptr<Bridge> Bridge::start(Options options) {
    std::shared_ptr<Bridge> bridge(new Bridge(std::move(options)));
    bridge->install_host_functions();
    bridge->engine_ = bridge->options_.make_engine(*bridge->host_);
    return bridge;
}

void Bridge::install_host_functions() {
    host_ = std::make_unique<contract::EngineHost>(contract::ModuleLoader(options_.files),
                                                   report_uncaught);
    core_handlers_ = std::make_unique<CoreHandlers>(*this);
    Registrar registrar(*this);
    contract::bindings::core::register_handlers(registrar, *core_handlers_);
    register_tokens(registrar, *this);
    register_timers(registrar, *this);
    if (options_.register_functions) {
        options_.register_functions(registrar);
    }
}

Bridge::~Bridge() {
    LUNEBAR_PRE(host_ == nullptr || !host_->is_running(),
                "a bridge is destroyed while JS is running; defer it with Scheduler::post");
    if (engine_) {
        engine_->shutdown();
        handles_.clear();
        engine_.reset();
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
    if (!engine_) {
        return;
    }
    engine_->shutdown();
    handles_.clear();
    if (host_->is_running()) {
        options_.scheduler.post([self = shared_from_this(), engine = std::move(engine_)] {});
    } else {
        engine_.reset();
    }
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
    if (kind == "ended") {
        retire(id);
    }
    deliver({callback, std::string(kind), std::move(payload)});
}

} // namespace lunebar::bridge
