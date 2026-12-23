#include "lunebar/pick/pick.hpp"

#include "lunebar/core/lookup.hpp"

#include <format>
#include <jq.h>
#include <limits>
#include <memory>
#include <unordered_map>
#include <vector>

namespace lunebar::pick {

namespace {

/// Past this many programs (a config building them on the fly) a thread's cache starts over.
constexpr std::size_t kCached = 256;

struct Teardown {
    void operator()(jq_state* state) const noexcept { jq_teardown(&state); }
};
using State = std::unique_ptr<jq_state, Teardown>;

/// A jv that is freed when it goes.
class Value {
public:
    explicit Value(jv value) noexcept : value_(value) {}
    ~Value() { jv_free(value_); }
    Value(const Value&) = delete;
    Value& operator=(const Value&) = delete;

    [[nodiscard]] bool valid() const noexcept { return jv_is_valid(value_) != 0; }
    [[nodiscard]] bool has_message() const noexcept {
        return jv_invalid_has_msg(jv_copy(value_)) != 0;
    }
    /// What an invalid value says: jq's `error("bad")` says `bad`, not the JSON string `"bad"`.
    [[nodiscard]] std::string message() const {
        const Value text(jv_invalid_get_msg(jv_copy(value_)));
        if (jv_get_kind(text.value_) == JV_KIND_STRING) {
            return jv_string_value(text.value_);
        }
        const Value dumped(jv_dump_string(jv_copy(text.value_), 0));
        return jv_string_value(dumped.value_);
    }
    [[nodiscard]] std::string dump() const {
        const Value text(jv_dump_string(jv_copy(value_), 0));
        return jv_string_value(text.value_);
    }
    /// Gives the jv up, to a call that takes it.
    [[nodiscard]] jv release() noexcept {
        const auto taken = value_;
        value_ = jv_null();
        return taken;
    }

private:
    jv value_;
};

std::string single(std::string_view what) {
    return std::format("the program produced {}; wrap it in [ ] to collect a stream", what);
}

// A compile error as jq words it: `jq: error: syntax error, ... at <top-level>, line 1:\n<code>`.
std::string compile_failure(const std::vector<std::string>& messages) {
    if (messages.empty()) {
        return "syntax error";
    }
    auto text = messages.front();
    constexpr std::string_view prefix = "jq: error: ";
    if (text.starts_with(prefix)) {
        text.erase(0, prefix.size());
    }
    // `nosuch/0 is not defined at <top-level>, line 1:` is an undefined function, not syntax.
    if (const auto at = text.find("is not defined"); at != std::string::npos) {
        return std::format("undefined {}", text.substr(0, at - 1));
    }
    return text.starts_with("syntax error") ? text.substr(0, text.find('\n'))
                                            : "syntax error: " + text;
}

void collect_message(void* sink, jv message) {
    const Value text(message);
    if (jv_get_kind(message) == JV_KIND_STRING) {
        static_cast<std::vector<std::string>*>(sink)->emplace_back(jv_string_value(message));
    }
}

std::expected<State, Failure> compile(const std::string& program) {
    State state(jq_init());
    if (!state) {
        return std::unexpected(Failure{"out of memory"});
    }
    // jq reads a program to its first NUL: the rest would be silently ignored.
    if (program.contains('\0')) {
        return std::unexpected(Failure{"syntax error: the program has a NUL character"});
    }
    std::vector<std::string> messages;
    jq_set_error_cb(state.get(), collect_message, &messages);
    if (jq_compile(state.get(), program.c_str()) == 0) {
        return std::unexpected(Failure{compile_failure(messages)});
    }
    jq_set_error_cb(state.get(), nullptr, nullptr);
    return state;
}

thread_local std::unordered_map<std::string, State> compiled;

std::expected<jq_state*, Failure> compiled_program(std::string_view program) {
    const std::string key(program);
    if (const auto* const found = core::find_mapped(compiled, key)) {
        return found->get();
    }
    auto state = compile(key);
    if (!state) {
        return std::unexpected(std::move(state.error()));
    }
    if (compiled.size() >= kCached) {
        compiled.clear();
    }
    return compiled.emplace(key, std::move(*state)).first->second.get();
}

/// libjq's parse error quotes the whole input (`... (while parsing '<text>')`), which for a large
/// payload is megabytes: only the position is kept.
std::string parse_failure(const Value& input) {
    auto text = input.message();
    if (const auto quoted = text.find(" (while parsing '"); quoted != std::string::npos) {
        text.erase(quoted);
    }
    return std::format("not JSON: {}", text);
}

/// Drops the VM's references to the parsed input when `apply` ends before the program ran out
/// (a second output, an error): a cached program would otherwise pin the tree until its next run.
class ResetOnExit {
public:
    explicit ResetOnExit(jq_state* state) noexcept : state_(state) {}
    ~ResetOnExit() { jq_start(state_, jv_null(), 0); }
    ResetOnExit(const ResetOnExit&) = delete;
    ResetOnExit& operator=(const ResetOnExit&) = delete;

private:
    jq_state* state_;
};

/// Why a result is invalid: what jq said, `halt`/`halt_error` ending the program, or no output.
std::string why_invalid(jq_state* state, const Value& result) {
    if (result.has_message()) {
        return result.message();
    }
    return jq_halted(state) != 0 ? "the program halted" : single("no output");
}

} // namespace

std::expected<std::string, Failure> apply(std::string_view program, std::string_view json) {
    const auto state = compiled_program(program);
    if (!state) {
        return std::unexpected(state.error());
    }
    if (json.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return std::unexpected(Failure{"not JSON: too large"});
    }
    Value input(jv_parse_sized(json.data(), static_cast<int>(json.size())));
    if (!input.valid()) {
        return std::unexpected(Failure{parse_failure(input)});
    }
    jq_start(*state, input.release(), 0);
    const ResetOnExit reset(*state);
    const Value first(jq_next(*state));
    if (!first.valid()) {
        return std::unexpected(Failure{why_invalid(*state, first)});
    }
    const Value second(jq_next(*state));
    if (second.valid()) {
        return std::unexpected(Failure{single("more than one output")});
    }
    // An invalid second result is the end of the stream, unless it carries an error or the
    // program halted (`1, ("x" | halt_error)`).
    if (second.has_message() || jq_halted(*state) != 0) {
        return std::unexpected(Failure{why_invalid(*state, second)});
    }
    return first.dump();
}

} // namespace lunebar::pick
