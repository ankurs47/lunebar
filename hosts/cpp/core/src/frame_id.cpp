#include "lunebar/core/frame_id.hpp"

#include <cctype>
#include <charconv>
#include <cstdint>

namespace lunebar::core {

namespace {

/// A cursor over JSON text. Every read returns false at the first thing that is not JSON.
class Scan {
public:
    explicit Scan(std::string_view text) noexcept : text_(text) {}

    bool open_object() {
        skip_space();
        return eat('{');
    }

    /// Whether the object has another key, and reads it (unescaped) into `key`.
    bool next_key(std::string& key) {
        skip_space();
        if (peek() == '}') {
            return false;
        }
        if (!first_) {
            if (!eat(',')) {
                return false;
            }
            skip_space();
        }
        first_ = false;
        if (!string(key)) {
            return false;
        }
        skip_space();
        return eat(':');
    }

    /// Reads the value as an id: a number or string; any other kind is none (and is skipped).
    bool id(std::optional<FrameId>& out) {
        skip_space();
        if (peek() == '"') {
            std::string text;
            if (!string(text)) {
                return false;
            }
            out = std::move(text);
            return true;
        }
        if (peek() == '-' || std::isdigit(static_cast<unsigned char>(peek())) != 0) {
            double value = 0;
            if (!number(value)) {
                return false;
            }
            out = value;
            return true;
        }
        return skip_value();
    }

    bool skip_value() {
        skip_space();
        switch (peek()) {
        case '"': {
            std::string ignored;
            return string(ignored);
        }
        case '{':
            return skip_nested('{', '}');
        case '[':
            return skip_nested('[', ']');
        default:
            return skip_literal();
        }
    }

private:
    [[nodiscard]] char peek() const { return at_ < text_.size() ? text_[at_] : '\0'; }

    bool eat(char c) {
        if (peek() != c) {
            return false;
        }
        ++at_;
        return true;
    }

    void skip_space() {
        while (at_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[at_])) != 0) {
            ++at_;
        }
    }

    [[nodiscard]] bool digit() const {
        return std::isdigit(static_cast<unsigned char>(peek())) != 0;
    }

    bool digits() {
        if (!digit()) {
            return false;
        }
        while (digit()) {
            ++at_;
        }
        return true;
    }

    // A JSON number: `-? (0 | [1-9][0-9]*) (. [0-9]+)? ([eE] [+-]? [0-9]+)?`, and then the end of
    // the token, so `01`, `1e+` and `1x` are not ids.
    bool number(double& out) {
        const auto start = at_;
        eat('-');
        if (!eat('0') && !digits()) {
            return false;
        }
        if (eat('.') && !digits()) {
            return false;
        }
        if (eat('e') || eat('E')) {
            if (!eat('+')) {
                eat('-');
            }
            if (!digits()) {
                return false;
            }
        }
        if (at_ < text_.size() &&
            std::string_view(",}] \t\r\n").find(text_[at_]) == std::string_view::npos) {
            return false;
        }
        const auto* begin = text_.data() + start;
        return std::from_chars(begin, text_.data() + at_, out).ec == std::errc();
    }

    // A number, `true`, `false` or `null`: up to the next structural character.
    bool skip_literal() {
        const auto start = at_;
        while (at_ < text_.size() &&
               std::string_view(",}] \t\r\n").find(text_[at_]) == std::string_view::npos) {
            ++at_;
        }
        return at_ > start;
    }

    // An object or array, to its matching end, with strings skipped whole.
    bool skip_nested(char open, char close) {
        int depth = 0;
        while (at_ < text_.size()) {
            const char c = text_[at_];
            if (c == '"') {
                std::string ignored;
                if (!string(ignored)) {
                    return false;
                }
                continue;
            }
            ++at_;
            depth += (c == open || c == '{' || c == '[') ? 1 : 0;
            depth -= (c == close || c == '}' || c == ']') ? 1 : 0;
            if (depth == 0) {
                return true;
            }
        }
        return false;
    }

    bool string(std::string& out) {
        out.clear();
        if (!eat('"')) {
            return false;
        }
        while (at_ < text_.size()) {
            const char c = text_[at_++];
            if (c == '"') {
                return true;
            }
            if (c != '\\') {
                out.push_back(c);
            } else if (!escape(out)) {
                return false;
            }
        }
        return false;
    }

    bool escape(std::string& out) {
        const char c = peek();
        ++at_;
        switch (c) {
        case 'b':
            out.push_back('\b');
            return true;
        case 'f':
            out.push_back('\f');
            return true;
        case 'n':
            out.push_back('\n');
            return true;
        case 'r':
            out.push_back('\r');
            return true;
        case 't':
            out.push_back('\t');
            return true;
        case '"':
        case '\\':
        case '/':
            out.push_back(c);
            return true;
        case 'u':
            return unicode(out);
        default:
            return false;
        }
    }

    bool hex4(std::uint32_t& unit) {
        if (at_ + 4 > text_.size()) {
            return false;
        }
        const auto* begin = text_.data() + at_;
        const auto parsed = std::from_chars(begin, begin + 4, unit, 16);
        if (parsed.ec != std::errc() || parsed.ptr != begin + 4) {
            return false;
        }
        at_ += 4;
        return true;
    }

    // `\uXXXX`, with a surrogate pair joined, as UTF-8.
    bool unicode(std::string& out) {
        std::uint32_t code = 0;
        if (!hex4(code)) {
            return false;
        }
        if (code >= 0xD800 && code < 0xDC00 && text_.substr(at_, 2) == "\\u") {
            at_ += 2;
            std::uint32_t low = 0;
            if (!hex4(low) || low < 0xDC00 || low >= 0xE000) {
                return false;
            }
            code = 0x10000 + ((code - 0xD800) << 10U) + (low - 0xDC00);
        }
        // A surrogate left alone (no partner, or a low one) is not a character.
        if (code >= 0xD800 && code < 0xE000) {
            return false;
        }
        append_utf8(out, code);
        return true;
    }

    static void append_utf8(std::string& out, std::uint32_t code) {
        if (code < 0x80) {
            out.push_back(static_cast<char>(code));
        } else if (code < 0x800) {
            out.push_back(static_cast<char>(0xC0U | (code >> 6U)));
            out.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
        } else if (code < 0x10000) {
            out.push_back(static_cast<char>(0xE0U | (code >> 12U)));
            out.push_back(static_cast<char>(0x80U | ((code >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
        } else {
            out.push_back(static_cast<char>(0xF0U | (code >> 18U)));
            out.push_back(static_cast<char>(0x80U | ((code >> 12U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | ((code >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
        }
    }

    std::string_view text_;
    std::size_t at_ = 0;
    bool first_ = true;
};

} // namespace

std::optional<FrameId> find_frame_id(std::string_view text, std::string_view field) {
    Scan scan(text);
    if (!scan.open_object()) {
        return std::nullopt;
    }
    std::string key;
    while (scan.next_key(key)) {
        if (key != field) {
            if (!scan.skip_value()) {
                return std::nullopt;
            }
            continue;
        }
        std::optional<FrameId> found;
        return scan.id(found) ? found : std::nullopt;
    }
    return std::nullopt;
}

} // namespace lunebar::core
