#include "lunebar/core/text.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace lunebar::core {

namespace {

std::optional<unsigned> hex_digit(char c) noexcept {
    if (c >= '0' && c <= '9') {
        return static_cast<unsigned>(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return static_cast<unsigned>(c - 'a' + 10);
    }
    if (c >= 'A' && c <= 'F') {
        return static_cast<unsigned>(c - 'A' + 10);
    }
    return std::nullopt;
}

// How many continuation bytes a lead byte announces, and what its first one may be: the others are
// always 0x80 to 0xBF. The narrower ranges after E0, ED, F0 and F4 are what rule out overlong
// forms, surrogates and code points past U+10FFFF.
struct Lead {
    std::size_t continuation;
    int first_low;
    int first_high;
};

std::optional<Lead> lead_of(unsigned char byte) noexcept {
    if (byte < 0x80) {
        return Lead{0, 0, 0};
    }
    if (byte >= 0xC2 && byte <= 0xDF) {
        return Lead{1, 0x80, 0xBF};
    }
    if (byte >= 0xE0 && byte <= 0xEF) {
        return Lead{2, byte == 0xE0 ? 0xA0 : 0x80, byte == 0xED ? 0x9F : 0xBF};
    }
    if (byte >= 0xF0 && byte <= 0xF4) {
        return Lead{3, byte == 0xF0 ? 0x90 : 0x80, byte == 0xF4 ? 0x8F : 0xBF};
    }
    return std::nullopt;
}

/// Whether a whole valid sequence starts at `text[i]`, and its length; else the length of the
/// broken one: the lead and the valid continuation bytes before the first that is not (or one
/// byte), which is what `String::from_utf8_lossy` replaces with one U+FFFD.
struct Decoded {
    bool valid;
    std::size_t length;
};

Decoded decode_at(std::string_view text, std::size_t i) noexcept {
    const auto lead = lead_of(static_cast<unsigned char>(text[i]));
    if (!lead) {
        return {false, 1};
    }
    int low = lead->first_low;
    int high = lead->first_high;
    std::size_t length = 1;
    for (; length <= lead->continuation; ++length) {
        if (i + length >= text.size()) {
            return {false, length};
        }
        const int byte = static_cast<unsigned char>(text[i + length]);
        if (byte < low || byte > high) {
            return {false, length};
        }
        low = 0x80;
        high = 0xBF;
    }
    return {true, length};
}

constexpr char lower_of(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

} // namespace

std::string ascii_lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), lower_of);
    return out;
}

bool equals_ignore_ascii_case(std::string_view a, std::string_view b) noexcept {
    return std::ranges::equal(a, b, [](char x, char y) { return lower_of(x) == lower_of(y); });
}

bool is_valid_utf8(std::string_view text) noexcept {
    for (std::size_t i = 0; i < text.size();) {
        const auto [valid, length] = decode_at(text, i);
        if (!valid) {
            return false;
        }
        i += length;
    }
    return true;
}

std::string to_valid_utf8(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const auto [valid, length] = decode_at(text, i);
        if (valid) {
            out.append(text.substr(i, length));
        } else {
            out.append("\xEF\xBF\xBD"); // U+FFFD
        }
        i += length;
    }
    return out;
}

std::optional<std::string> percent_decode(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') {
            out.push_back(text[i]);
            continue;
        }
        const bool complete = i + 2 < text.size();
        const auto high = complete ? hex_digit(text[i + 1]) : std::nullopt;
        const auto low = complete ? hex_digit(text[i + 2]) : std::nullopt;
        if (!high || !low) {
            return std::nullopt;
        }
        out.push_back(static_cast<char>((*high << 4) | *low));
        i += 2;
    }
    return out;
}

} // namespace lunebar::core
