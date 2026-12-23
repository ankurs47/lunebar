#include "lunebar/services/sensors/hwmon.hpp"

#include "lunebar/core/files.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <set>
#include <system_error>
#include <tuple>

namespace lunebar::services::sensors {

namespace fs = std::filesystem;

namespace {

/// The sysfs prefix of each kind, and how many of its files' units make one of ours.
struct Unit {
    Kind kind;
    std::string_view prefix;
    double per;
};

constexpr Unit kUnits[] = {{Kind::Temperature, "temp", 1e3},
                           {Kind::Fan, "fan", 1.0},
                           {Kind::Voltage, "in", 1e3},
                           {Kind::Current, "curr", 1e3},
                           {Kind::Power, "power", 1e6}};

std::optional<std::string> text_of(const fs::path& path) {
    std::optional<std::string> text;
    try {
        text = core::read_text_file(path.string());
    } catch (const std::exception&) {
        // An input with nothing behind it (a header with nothing plugged in) reads ENODATA.
        return std::nullopt;
    }
    if (!text) {
        return std::nullopt;
    }
    const auto first = text->find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return std::nullopt;
    }
    const auto last = text->find_last_not_of(" \t\r\n");
    return text->substr(first, last - first + 1);
}

std::optional<double> number_of(const fs::path& path) {
    const auto text = text_of(path);
    if (!text) {
        return std::nullopt;
    }
    double value = 0.0;
    const auto [end, error] = std::from_chars(text->data(), text->data() + text->size(), value);
    if (error != std::errc() || end != text->data() + text->size()) {
        return std::nullopt;
    }
    return value;
}

// A limit the driver left unset: -273.15 °C (absolute zero) for temperatures, 0 for the rest.
// NVMe drives write 65535 K (65261.85 °C) for a limit they do not have.
bool known(Kind kind, double limit) {
    return kind == Kind::Temperature ? limit > -273.0 && limit < 250.0 : limit > 0.0;
}

struct Chip {
    fs::path path;
    std::string name;
    /// Its device's name (`0000:0a:00.0`, `nvme0`), telling apart chips of one name.
    std::optional<std::string> device;
    std::vector<std::string> files;

    [[nodiscard]] std::string folder() const { return path.filename().string(); }
    [[nodiscard]] std::vector<std::string> inputs(std::string_view prefix) const;
    [[nodiscard]] std::vector<Reading> of_kind(const std::string& id, const Unit& unit) const;
};

std::optional<Chip> chip_at(const fs::path& path) {
    auto name = text_of(path / "name");
    if (!name) {
        return std::nullopt;
    }
    Chip chip{.path = path, .name = std::move(*name), .device = {}, .files = {}};
    std::error_code error;
    if (const auto device = fs::canonical(path / "device", error); !error) {
        chip.device = device.filename().string();
    }
    for (const auto& entry : fs::directory_iterator(path, error)) {
        chip.files.push_back(entry.path().filename().string());
    }
    if (error) {
        return std::nullopt;
    }
    return chip;
}

// `temp1`, `temp3`, `temp10`: the names with an `_input` or `_average` file, by number.
std::vector<std::string> Chip::inputs(std::string_view prefix) const {
    std::set<unsigned> numbers;
    for (const auto& file : files) {
        std::string_view input = file;
        for (const std::string_view suffix : {"_input", "_average"}) {
            if (input.ends_with(suffix)) {
                input.remove_suffix(suffix.size());
                break;
            }
        }
        if (input.size() == file.size() || !input.starts_with(prefix)) {
            continue;
        }
        input.remove_prefix(prefix.size());
        unsigned number = 0;
        const auto [end, error] =
            std::from_chars(input.data(), input.data() + input.size(), number);
        if (error == std::errc() && end == input.data() + input.size()) {
            numbers.insert(number);
        }
    }
    std::vector<std::string> names;
    names.reserve(numbers.size());
    for (const auto number : numbers) {
        names.push_back(std::format("{}{}", prefix, number));
    }
    return names;
}

// The kind's inputs, by number. An input that cannot be read (a header with nothing plugged in
// reads ENODATA) is left out. Ids name the input, not the label: labels repeat across kinds
// (asusec's `CPU` temperature and `CPU` current).
std::vector<Reading> Chip::of_kind(const std::string& id, const Unit& unit) const {
    // Divided, not multiplied by a fraction: 237 / 1000 is 0.237, 237 * 0.001 is not quite.
    const auto value = [&](const std::string& file) {
        return number_of(path / file).transform([&](double n) { return n / unit.per; });
    };
    std::vector<Reading> found;
    for (const auto& input : inputs(unit.prefix)) {
        const auto now = value(input + "_input").or_else([&] { return value(input + "_average"); });
        if (!now) {
            continue;
        }
        const auto high = value(input + "_max").or_else([&] { return value(input + "_cap"); });
        const auto critical = value(input + "_crit");
        found.push_back({.id = std::format("{}/{}", id, input),
                         .chip = name,
                         .label = text_of(path / (input + "_label")).value_or(input),
                         .kind = unit.kind,
                         .value = *now,
                         .high = high.and_then([&](double h) -> std::optional<double> {
                             return known(unit.kind, h) ? std::optional(h) : std::nullopt;
                         }),
                         .critical = critical.and_then([&](double c) -> std::optional<double> {
                             return known(unit.kind, c) ? std::optional(c) : std::nullopt;
                         })});
    }
    return found;
}

// A chip's id is its name, with its device after an `@` when another chip has the same name (two
// NVMe drives): stable across boots, unlike `hwmonN`. Without a device to tell them apart, the
// `hwmonN` folder does: unique, if not stable.
std::vector<std::string> chip_ids(const std::vector<Chip>& chips) {
    const auto count = [&](auto same) { return std::ranges::count_if(chips, same); };
    std::vector<std::string> ids;
    for (const auto& chip : chips) {
        if (count([&](const Chip& other) { return other.name == chip.name; }) == 1) {
            ids.push_back(chip.name);
        } else if (chip.device && count([&](const Chip& other) {
                                      return other.name == chip.name && other.device == chip.device;
                                  }) == 1) {
            ids.push_back(std::format("{}@{}", chip.name, *chip.device));
        } else {
            ids.push_back(std::format("{}@{}", chip.name, chip.folder()));
        }
    }
    return ids;
}

} // namespace

std::vector<Reading> read_hwmon(const fs::path& root) {
    std::vector<Chip> chips;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(root, error)) {
        if (auto chip = chip_at(entry.path())) {
            chips.push_back(std::move(*chip));
        }
    }
    std::ranges::sort(chips, [](const Chip& a, const Chip& b) {
        return std::tie(a.name, a.device, a.path) < std::tie(b.name, b.device, b.path);
    });
    const auto ids = chip_ids(chips);
    std::vector<Reading> readings;
    for (std::size_t i = 0; i < chips.size(); ++i) {
        for (const auto& unit : kUnits) {
            auto found = chips[i].of_kind(ids[i], unit);
            readings.insert(readings.end(), std::make_move_iterator(found.begin()),
                            std::make_move_iterator(found.end()));
        }
    }
    return readings;
}

} // namespace lunebar::services::sensors
