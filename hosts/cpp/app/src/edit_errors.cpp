#include "lunebar/app/edit_errors.hpp"

#include <ranges>
#include <string>
#include <utility>

namespace lunebar::app {

template <typename Change> void EditErrors::change(Change&& change) {
    if (std::forward<Change>(change)()) {
        update();
    }
}

void EditErrors::config_ran(bool notify_errors, const std::optional<std::string>& error) {
    change([&] {
        const bool notify_changed = std::exchange(notify_, notify_errors) != notify_errors;
        bool failure_changed = false;
        if (error) {
            const auto found = failing_.find(Part::Config);
            failure_changed = found == failing_.end() || found->second != *error;
            failing_[Part::Config] = *error;
        } else {
            failure_changed = failing_.erase(Part::Config) > 0;
        }
        return notify_changed || failure_changed;
    });
}

void EditErrors::config_failed(const std::string& error) {
    change([&] {
        if (!notify_) {
            notify_ = true;
        }
        failing_[Part::Config] = error;
        return true;
    });
}

void EditErrors::styles_parsed(const std::vector<std::string>& errors) {
    change([&] {
        if (errors.empty()) {
            return failing_.erase(Part::Styles) > 0;
        }
        failing_[Part::Styles] =
            errors | std::views::join_with('\n') | std::ranges::to<std::string>();
        return true;
    });
}

void EditErrors::update() {
    if (showing_) {
        stale_ = true;
    } else if (notify_ == true && !failing_.empty()) {
        showing_ = true;
        notifier_.show(id_, kSummary, body(), [self = weak_from_this()](std::uint32_t id) {
            if (const auto errors = self.lock()) {
                errors->shown(id);
            }
        });
    } else if (id_ != 0) {
        notifier_.close(std::exchange(id_, 0));
    }
}

void EditErrors::shown(std::uint32_t id) {
    showing_ = false;
    id_ = id;
    if (std::exchange(stale_, false)) {
        update();
    }
}

std::string EditErrors::body() const {
    const auto first_lines = [](const std::string& error) {
        return error | std::views::split('\n') | std::views::take(kMaxLines) |
               std::views::join_with('\n') | std::ranges::to<std::string>();
    };
    return failing_ | std::views::values | std::views::transform(first_lines) |
           std::views::join_with(std::string("\n\n")) | std::ranges::to<std::string>();
}

} // namespace lunebar::app
