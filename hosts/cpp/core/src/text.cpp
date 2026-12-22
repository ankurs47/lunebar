#include "lunebar/core/text.hpp"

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

// How many continuation bytes a lead byte announces, and the smallest code point that needs them.
struct Lead {
    std::size_t continuation;
    std::uint32_t first;
    std::uint32_t bits;
};

std::optional<Lead> lead_of(unsigned char byte) noexcept {
    if (byte < 0x80) {
        return Lead{0, 0, byte};
    }
    if (byte >= 0xC2 && byte <= 0xDF) {
        return Lead{1, 0x80, byte & 0x1Fu};
    }
    if (byte >= 0xE0 && byte <= 0xEF) {
        return Lead{2, 0x800, byte & 0x0Fu};
    }
    if (byte >= 0xF0 && byte <= 0xF4) {
        return Lead{3, 0x10000, byte & 0x07u};
    }
    return std::nullopt;
}

/// The code point at `text[i]` when a whole valid sequence starts there, and its length; else the
/// length of the broken sequence (a lead and the continuation bytes that follow it, or one byte).
struct Decoded {
    bool valid;
    std::size_t length;
};

Decoded decode_at(std::string_view text, std::size_t i) noexcept {
    const auto lead = lead_of(static_cast<unsigned char>(text[i]));
    if (!lead) {
        return {false, 1};
    }
    std::uint32_t code = lead->bits;
    std::size_t length = 1;
    for (; length <= lead->continuation; ++length) {
        const auto byte =
            i + length < text.size() ? static_cast<unsigned char>(text[i + length]) : 0u;
        if ((byte & 0xC0u) != 0x80u) {
            return {false, length};
        }
        code = (code << 6) | (byte & 0x3Fu);
    }
    const bool surrogate = code >= 0xD800 && code <= 0xDFFF;
    return {code >= lead->first && code <= 0x10FFFF && !surrogate, length};
}

} // namespace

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
