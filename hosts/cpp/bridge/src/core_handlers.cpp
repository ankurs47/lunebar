#include "core_handlers.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/assert.hpp"
#include "lunebar/core/log.hpp"

#include <climits>

#include <algorithm>
#include <filesystem>
#include <format>
#include <ostream>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;

namespace {

Value path_value(const std::filesystem::path& path) {
    return Value(path.string());
}

std::int64_t microseconds(auto duration) {
    return std::chrono::duration_cast<std::chrono::microseconds>(duration).count();
}

core::LogLevel level_named(std::string_view name) {
    if (name == "debug") {
        return core::LogLevel::Debug;
    }
    if (name == "info") {
        return core::LogLevel::Info;
    }
    if (name == "warn") {
        return core::LogLevel::Warn;
    }
    if (name == "error") {
        return core::LogLevel::Error;
    }
    throw HostError::invalid(std::format("no level '{}'", name));
}

/// `widget: file:line: message`, each part only when JS knew it.
std::string console_line(const std::optional<std::string>& widget,
                         const std::optional<std::string>& file, std::int64_t line,
                         std::string_view message) {
    std::string text;
    if (widget) {
        text += std::format("{}: ", *widget);
    }
    if (file) {
        text += std::format("{}:{}: ", *file, std::max<std::int64_t>(line, 0));
    }
    return text + std::string(message);
}

} // namespace

Value CoreHandlers::info() {
    const auto& info = bridge_.options_.info;
    contract::ValueObject env;
    for (const auto& [name, value] : info.env) {
        env.emplace_back(name, value);
    }
    return Value::object({
        {"version", info.version},
        {"config_dir", path_value(info.config_dir)},
        {"home_dir", path_value(info.home_dir)},
        {"hostname", info.hostname},
        {"env", Value::object(std::move(env))},
        {"test_file", info.test_file ? path_value(*info.test_file) : Value()},
        {"display", info.display},
    });
}

Value CoreHandlers::exit(std::int64_t code) {
    const auto clamped = std::clamp<std::int64_t>(code, INT_MIN, INT_MAX);
    LUNEBAR_PRE(static_cast<bool>(bridge_.options_.on_exit), "exit needs Options::on_exit");
    bridge_.options_.on_exit(static_cast<int>(clamped));
    return {};
}

Value CoreHandlers::free(std::uint32_t handle) {
    static_cast<void>(bridge_.handles_.free(handle));
    return {};
}

Value CoreHandlers::handle_counts() {
    contract::ValueObject counts;
    for (const auto& [kind, count] : bridge_.handles_.counts()) {
        counts.emplace_back(kind, static_cast<std::int64_t>(count));
    }
    return Value::object(std::move(counts));
}

Value CoreHandlers::track_module(std::string path) {
    auto& tracked = bridge_.tracked_;
    if (std::ranges::find(tracked, path) == tracked.end()) {
        tracked.push_back(std::move(path));
    }
    return {};
}

Value CoreHandlers::log(std::string level, std::string source, std::optional<std::string> widget,
                        std::optional<std::string> file, std::int64_t line, std::string message) {
    core::log(level_named(level), source, "{}", console_line(widget, file, line, message));
    return {};
}

Value CoreHandlers::print(std::string text, std::optional<bool> stderr) {
    auto& out = stderr.value_or(false) ? bridge_.options_.err : bridge_.options_.out;
    out << text << '\n' << std::flush;
    return {};
}

Value CoreHandlers::file_exists(std::string path) {
    std::error_code ignored;
    return Value(std::filesystem::exists(path, ignored));
}

Value CoreHandlers::monotonic_us() {
    return Value(microseconds(bridge_.options_.scheduler.now().time_since_epoch()));
}

Value CoreHandlers::real_us() {
    return Value(microseconds(bridge_.options_.wall_clock().time_since_epoch()));
}

} // namespace lunebar::bridge
