#pragma once

#include "lunebar/core/notifier.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunebar::testing {

/// A notification daemon that records what it is asked. A `show` is answered at once with id 7,
/// or held until `finish` when `hold` is set.
class FakeNotifier final : public core::Notifier {
public:
    struct Call {
        std::string what;     // "show" or "close"
        std::uint32_t id = 0; // `replaces` of a show, the id of a close
        std::string summary;
        std::string body;
        bool operator==(const Call&) const = default;
    };

    bool hold = false;

    void show(std::uint32_t replaces, std::string_view summary, std::string_view body,
              Shown shown) override {
        calls.push_back({"show", replaces, std::string(summary), std::string(body)});
        if (hold) {
            held_ = std::move(shown);
        } else {
            shown(kId);
        }
    }

    void close(std::uint32_t id) override { calls.push_back({"close", id, "", ""}); }

    /// Answers the held `show`.
    void finish() {
        if (held_) {
            auto shown = std::exchange(held_, std::nullopt);
            (*shown)(kId);
        }
    }

    static constexpr std::uint32_t kId = 7;
    std::vector<Call> calls;

private:
    std::optional<Shown> held_;
};

} // namespace lunebar::testing
