#pragma once

#include "lunebar/core/notifier.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::app {

/// One desktop notification for what is broken in the config right now: the user's init.js
/// and style.css. It is replaced as the errors change and taken down when both are fixed.
class EditErrors : public std::enable_shared_from_this<EditErrors> {
public:
    static constexpr auto kSummary = "Lunebar: an edit didn't load";
    /// Lines of one part's error that the body keeps.
    static constexpr std::size_t kMaxLines = 6;

    [[nodiscard]] static std::shared_ptr<EditErrors> create(core::Notifier& notifier) {
        return std::shared_ptr<EditErrors>(new EditErrors(notifier));
    }

    /// The config ran (`error` is what it threw, if it did). `notify_errors` is the config's
    /// own choice, from its `notify_errors` option.
    void config_ran(bool notify_errors, const std::optional<std::string>& error);
    /// Nothing loaded at all.
    void config_failed(const std::string& error);
    /// The style files were parsed: the errors found, none when they are fine.
    void styles_parsed(const std::vector<std::string>& errors);

private:
    enum class Part : unsigned char { Config, Styles };

    explicit EditErrors(core::Notifier& notifier) : notifier_(notifier) {}

    template <typename Change> void change(Change&& change);
    void update();
    void shown(std::uint32_t id);
    [[nodiscard]] std::string body() const;

    core::Notifier& notifier_;
    std::map<Part, std::string> failing_;
    std::optional<bool> notify_;
    std::uint32_t id_ = 0;
    bool showing_ = false;
    // The errors changed while a notification was being shown.
    bool stale_ = false;
};

} // namespace lunebar::app
