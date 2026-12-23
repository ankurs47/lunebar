#include "lunebar/services/location/zones.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <ranges>

namespace lunebar::services::location {

namespace {

bool is_digit(char each) {
    return each >= '0' && each <= '9';
}

// The first `Count` fields of `line`, or none when it has fewer.
template <std::size_t Count>
std::optional<std::array<std::string_view, Count>> fields(std::string_view line, char delimiter,
                                                          bool skip_empty) {
    std::array<std::string_view, Count> found;
    std::size_t count = 0;
    for (const auto part : std::views::split(line, delimiter)) {
        if (count == Count) {
            break;
        }
        if (!part.empty() || !skip_empty) {
            found[count++] = std::string_view(part);
        }
    }
    return count == Count ? std::optional(found) : std::nullopt;
}

std::optional<int> whole(std::string_view digits) {
    int value = 0;
    const auto* const end = std::to_address(digits.end());
    const auto [stopped, error] = std::from_chars(std::to_address(digits.begin()), end, value);
    return error == std::errc{} && stopped == end ? std::optional(value) : std::nullopt;
}

// A sign, `degree_digits` digits of degrees, two of minutes, and maybe two of seconds.
std::optional<double> angle(std::string_view text, std::size_t degree_digits) {
    if (text.empty() || (text.front() != '+' && text.front() != '-')) {
        return std::nullopt;
    }
    const auto digits = text.substr(1);
    if (!std::ranges::all_of(digits, is_digit) || digits.size() < degree_digits) {
        return std::nullopt;
    }
    const auto extra = digits.size() - degree_digits;
    if (extra != 2 && extra != 4) {
        return std::nullopt;
    }
    const auto degrees = whole(digits.substr(0, degree_digits));
    const auto minutes = whole(digits.substr(degree_digits, 2));
    const auto seconds = extra == 4 ? whole(digits.substr(degree_digits + 2, 2)) : std::optional(0);
    if (!degrees || !minutes || !seconds) {
        return std::nullopt;
    }
    const auto sign = text.front() == '-' ? -1.0 : 1.0;
    return sign * (*degrees + (*minutes / 60.0) + (*seconds / 3600.0));
}

} // namespace

std::optional<Coordinates> iso6709(std::string_view position) {
    const auto split = position.find_first_of("+-", 1);
    if (split == std::string_view::npos) {
        return std::nullopt;
    }
    const auto latitude = angle(position.substr(0, split), 2);
    const auto longitude = angle(position.substr(split), 3);
    if (!latitude || !longitude) {
        return std::nullopt;
    }
    return Coordinates{.latitude = *latitude, .longitude = *longitude};
}

std::optional<Coordinates> coordinates(std::string_view table, std::string_view zone) {
    for (const auto line : std::views::split(table, '\n')) {
        const std::string_view text(line);
        if (text.starts_with('#')) {
            continue;
        }
        if (const auto columns = fields<3>(text, '\t', false); columns && (*columns)[2] == zone) {
            return iso6709((*columns)[1]);
        }
    }
    return std::nullopt;
}

std::optional<std::string_view> link_target(std::string_view zi, std::string_view zone) {
    for (const auto line : std::views::split(zi, '\n')) {
        if (const auto words = fields<3>(std::string_view(line), ' ', true);
            words && (*words)[0] == "L" && (*words)[2] == zone) {
            return (*words)[1];
        }
    }
    return std::nullopt;
}

} // namespace lunebar::services::location
