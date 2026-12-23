#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/core/task.hpp"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace lunebar::services {

/// A write a backend makes: it ends once the daemon has answered, and throws `core::Error`, whose
/// message is a reason a person can read, when it refuses. Lazy, like every `core::Task`.
using Write = core::Task<void>;

/// A write already answered, for a sender with nothing to send.
[[nodiscard]] Write nothing_sent();

/// Equal at any depth, with a whole float equal to the same integer (JS sends whole numbers as
/// integers: 50 from a slider is the level 50.0).
[[nodiscard]] bool same(const contract::Value& a, const contract::Value& b);

/// Coalesced writes for writable fields: one write per key in flight, only the newest value
/// waiting behind it, and a value equal to the current or wanted one never sent. Dragging a
/// slider therefore never builds a queue at the daemon.
class Setter : public std::enable_shared_from_this<Setter> {
public:
    /// Sends one write; the task it returns ends when the daemon has answered.
    using Send = std::function<Write(const std::string& key, const contract::Value& value)>;

    /// `target` is the service's name, for the log.
    [[nodiscard]] static std::shared_ptr<Setter> make(std::string target, Send send);

    /// Writes `value` to `key`, whose confirmed value is `current`.
    void write(const std::string& key, contract::Value value, const contract::Value& current);

    /// Sends a write nobody waits for (a method that returns at once); a refusal is logged as
    /// `what` failing.
    void send_logged(std::string what, Write write);

private:
    struct Slot {
        contract::Value in_flight;
        std::optional<contract::Value> waiting;
    };

    Setter(std::string target, Send send) : target_(std::move(target)), send_(std::move(send)) {}

    void send_now(const std::string& key, const contract::Value& value);
    void answered(const std::string& key);

    static core::Task<void> run(std::stop_token stop, std::weak_ptr<Setter> weak,
                                std::string target, std::string key, Write sent);
    static core::Task<void> log_failure(std::stop_token stop, std::string target, std::string what,
                                        Write sent);

    std::string target_;
    Send send_;
    std::map<std::string, Slot> slots_;
    core::TaskScope tasks_;
};

} // namespace lunebar::services
