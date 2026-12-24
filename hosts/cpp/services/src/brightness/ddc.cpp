#include "lunebar/services/brightness/ddc.hpp"

#include "lunebar/services/brightness/backlight.hpp"

#include <cctype>
#include <charconv>
#include <chrono>
#include <format>
#include <ranges>

namespace lunebar::services::brightness {

using namespace std::chrono_literals;

namespace {

constexpr auto kDetectTimeout = 15s;
constexpr auto kCallTimeout = 5s;

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

std::optional<std::uint32_t> unsigned_of(std::string_view text) {
    std::uint32_t value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    const bool whole = parsed.ec == std::errc() && parsed.ptr == text.data() + text.size();
    return whole ? std::optional(value) : std::nullopt;
}

// One `Display` block as it is read: the bus is what makes it a monitor.
struct Block {
    std::optional<std::uint32_t> bus;
    std::string model;
    std::optional<std::string> output;
};

void note(Block& block, std::string_view key, std::string_view value) {
    if (key == "I2C bus") {
        constexpr std::string_view prefix = "/dev/i2c-";
        block.bus =
            value.starts_with(prefix) ? unsigned_of(value.substr(prefix.size())) : std::nullopt;
    } else if (key == "DRM connector" || key == "DRM_connector") {
        block.output = connector_name(value);
    } else if (key == "Monitor") {
        // `MFG:Model:Serial`
        const auto first = value.find(':');
        const auto rest =
            first == std::string_view::npos ? std::string_view() : value.substr(first + 1);
        block.model = std::string(trimmed(rest.substr(0, rest.find(':'))));
    }
}

void finish(std::optional<Block>& block, std::vector<Monitor>& monitors) {
    if (block && block->bus) {
        monitors.push_back({.bus = *block->bus,
                            .model = std::move(block->model),
                            .output = std::move(block->output)});
    }
    block.reset();
}

} // namespace

std::vector<Monitor> parse_detect(std::string_view text) {
    std::vector<Monitor> monitors;
    std::optional<Block> block;
    for (const auto part : std::views::split(text, '\n')) {
        const std::string_view line(part.begin(), part.end());
        if (!line.empty() && std::isspace(static_cast<unsigned char>(line.front())) == 0) {
            finish(block, monitors);
            if (line.starts_with("Display ")) {
                block.emplace();
            }
            continue;
        }
        const auto colon = line.find(':');
        if (!block || colon == std::string_view::npos) {
            continue;
        }
        note(*block, trimmed(line.substr(0, colon)), trimmed(line.substr(colon + 1)));
    }
    finish(block, monitors);
    return monitors;
}

std::optional<std::pair<std::uint32_t, std::uint32_t>> parse_vcp(std::string_view text) {
    std::vector<std::string_view> words;
    for (const auto word : std::views::split(trimmed(text), ' ')) {
        if (word.begin() != word.end()) {
            words.emplace_back(word.begin(), word.end());
        }
    }
    if (words.size() < 5 || words[0] != "VCP" || words[1] != "10" || words[2] != "C") {
        return std::nullopt;
    }
    const auto current = unsigned_of(words[3]);
    const auto max = unsigned_of(words[4]);
    if (!current || !max || *max == 0) {
        return std::nullopt;
    }
    return std::pair(*current, *max);
}

std::vector<std::string> on_bus(std::uint32_t bus, std::vector<std::string> command) {
    std::vector<std::string> args{"--bus", std::to_string(bus), "--skip-ddc-checks"};
    args.insert(args.end(), std::make_move_iterator(command.begin()),
                std::make_move_iterator(command.end()));
    return args;
}

core::Task<std::string> Ddc::run(std::vector<std::string> args, std::chrono::milliseconds limit,
                                 std::stop_token stop) const {
    std::vector<std::string> argv{"ddcutil"};
    // The subcommand, past `--bus N` and the other options.
    const auto word = std::ranges::find_if(args, [](const std::string& arg) {
        return std::isalpha(static_cast<unsigned char>(arg[0]));
    });
    const auto shown = std::format("ddcutil {}", word == args.end() ? "" : *word);
    argv.insert(argv.end(), args.begin(), args.end());
    core::ProcessOutput output;
    try {
        output = co_await executor_.run({.argv = std::move(argv)}, limit, std::move(stop));
    } catch (const core::Error& error) {
        throw core::Error::failed(error.kind() == core::ErrorKind::TimedOut
                                      ? shown + " timed out"
                                      : std::string(error.what()));
    }
    if (output.exit_code != 0) {
        const auto reason = trimmed(output.stderr_text);
        throw core::Error::failed(reason.empty() ? "ddcutil failed" : std::string(reason));
    }
    co_return output.stdout_text;
}

core::Task<std::vector<Monitor>> Ddc::detect(std::stop_token stop) const {
    co_return parse_detect(co_await run({"detect", "--terse"}, kDetectTimeout, std::move(stop)));
}

core::Task<std::pair<std::uint32_t, std::uint32_t>> Ddc::read(std::uint32_t bus,
                                                              std::stop_token stop) const {
    const auto text =
        co_await run(on_bus(bus, {"getvcp", "10", "--brief"}), kCallTimeout, std::move(stop));
    const auto levels = parse_vcp(text);
    if (!levels) {
        throw core::Error::failed("unexpected getvcp output: " + std::string(trimmed(text)));
    }
    co_return *levels;
}

core::Task<void> Ddc::write(std::uint32_t bus, std::uint32_t raw, std::stop_token stop) const {
    // Named first: gcc 15 can't gimplify a braced list that lives inside a `co_await`.
    auto command = on_bus(bus, {"setvcp", "10", std::to_string(raw), "--noverify"});
    (void)co_await run(std::move(command), kCallTimeout, std::move(stop));
}

} // namespace lunebar::services::brightness
