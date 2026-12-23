#include "lunebar/services/compositor/niri/requests.hpp"

#include <nlohmann/json.hpp>

#include <charconv>
#include <format>
#include <utility>

namespace lunebar::services::compositor::niri {

using Json = nlohmann::json;

namespace {

std::expected<std::uint64_t, std::string> id_of(const std::string& id) {
    std::uint64_t number = 0;
    const auto* const end = id.data() + id.size();
    const auto [stop, error] = std::from_chars(id.data(), end, number);
    if (error != std::errc() || stop != end) {
        return std::unexpected(std::format("no such id: \"{}\"", id));
    }
    return number;
}

std::expected<Json, std::string> action(const Command& command) {
    using Kind = Command::Kind;
    switch (command.kind) {
    case Kind::FocusWorkspace:
        return id_of(command.id).transform([](std::uint64_t id) {
            return Json{{"FocusWorkspace", {{"reference", {{"Id", id}}}}}};
        });
    case Kind::FocusWindow:
        return id_of(command.id).transform([](std::uint64_t id) {
            return Json{{"FocusWindow", {{"id", id}}}};
        });
    case Kind::CloseWindow:
        return id_of(command.id).transform([](std::uint64_t id) {
            return Json{{"CloseWindow", {{"id", id}}}};
        });
    case Kind::MoveWindow: {
        const auto window = id_of(command.id);
        const auto workspace = id_of(command.workspace);
        if (!window) {
            return std::unexpected(window.error());
        }
        if (!workspace) {
            return std::unexpected(workspace.error());
        }
        // Focus stays where it is: the window is brought, not followed.
        return Json{
            {"MoveWindowToWorkspace",
             {{"window_id", *window}, {"reference", {{"Id", *workspace}}}, {"focus", false}}}};
    }
    case Kind::SetKeyboardLayout:
        if (command.index > 255) {
            return std::unexpected(std::format("no layout {}", command.index));
        }
        return Json{{"SwitchLayout", {{"layout", {{"Index", command.index}}}}}};
    case Kind::NextKeyboardLayout:
        return Json{{"SwitchLayout", {{"layout", "Next"}}}};
    case Kind::ToggleOverview:
        return Json{{"ToggleOverview", Json::object()}};
    case Kind::PowerOffMonitors:
        return Json{{"PowerOffMonitors", Json::object()}};
    case Kind::Quit:
        // The bar's quit is already a decision; Niri's own dialog would ask again.
        return Json{{"Quit", {{"skip_confirmation", true}}}};
    }
    std::unreachable();
}

} // namespace

std::expected<std::string, std::string> request(const Command& command) {
    return action(command).transform(
        [](const Json& each) { return Json{{"Action", each}}.dump() + "\n"; });
}

} // namespace lunebar::services::compositor::niri
