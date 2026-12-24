#include "lunebar/services/network/rates.hpp"

#include <charconv>
#include <chrono>
#include <fstream>

namespace lunebar::services::network {

std::optional<std::pair<double, double>> Rates::next(std::string_view device, const Counters& now) {
    const bool same = device_ == device;
    const auto last = std::exchange(last_, now);
    device_ = std::string(device);
    if (!same || !last || now.rx < last->rx || now.tx < last->tx) {
        return std::nullopt;
    }
    const auto seconds = std::chrono::duration<double>(now.at - last->at).count();
    if (seconds <= 0.0) {
        return std::nullopt;
    }
    return std::pair(static_cast<double>(now.rx - last->rx) / seconds,
                     static_cast<double>(now.tx - last->tx) / seconds);
}

void Rates::reset() {
    device_.reset();
    last_.reset();
}

namespace {

std::optional<std::uint64_t> statistic(const std::filesystem::path& folder, const char* name) {
    std::ifstream file(folder / name);
    std::string text;
    if (!std::getline(file, text)) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() ? std::optional(value) : std::nullopt;
}

} // namespace

std::optional<Counters> read_counters(const std::string& device,
                                      const std::filesystem::path& root) {
    const auto folder = root / device / "statistics";
    const auto rx = statistic(folder, "rx_bytes");
    const auto tx = statistic(folder, "tx_bytes");
    if (!rx || !tx) {
        return std::nullopt;
    }
    return Counters{.rx = *rx, .tx = *tx, .at = core::Clock::now()};
}

} // namespace lunebar::services::network
