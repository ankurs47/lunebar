#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"
#include "lunebar/core/icons.hpp"

#include <map>

namespace Gtk {
class Image;
}

namespace lunebar::bridge {

/// The `icons` host functions: what a `Gtk::Image` shows (a theme name, a file, a glyph, an app's
/// icon), and the installed apps.
class IconHandlers final : public contract::bindings::icons::Handlers {
public:
    explicit IconHandlers(Bridge& bridge);

    contract::Value show_icon(std::uint32_t id, std::string kind,
                              const contract::Value& value) override;
    contract::Value glyph_covered(std::uint32_t codepoint) override;
    contract::Value app_launch(std::string id, std::optional<std::string> action) override;
    core::Task<contract::Value> app_lookup(std::string app_id, std::stop_token stop) override;

    [[nodiscard]] std::size_t waiting_count() const noexcept { return waiting_.size(); }

private:
    [[nodiscard]] Gtk::Image& image(std::uint32_t id) const;
    void show_app(std::uint32_t id, Gtk::Image& target, std::string app_id);
    [[nodiscard]] core::Task<void> show_app_when_read(std::uint32_t id, std::string app_id,
                                                      std::stop_token stop);

    Bridge& bridge_;
    core::IconOverrides overrides_;
    /// The app each image waits for, by widget id; a later `show_icon` replaces or clears it.
    std::map<std::uint32_t, std::string> waiting_;
    core::TaskScope scope_; // last: its tasks use the rest
};

} // namespace lunebar::bridge
