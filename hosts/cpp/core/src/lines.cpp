#include "lunebar/core/lines.hpp"

#include "lunebar/core/text.hpp"

namespace lunebar::core {

namespace {

void append(std::optional<std::string>& batch, std::string_view line) {
    if (line.ends_with('\r')) {
        line.remove_suffix(1);
    }
    if (batch) {
        batch->push_back('\n');
        batch->append(to_valid_utf8(line));
    } else {
        batch = to_valid_utf8(line);
    }
}

} // namespace

std::optional<std::string> LineSplitter::push(std::string_view chunk) {
    partial_.append(chunk);
    std::optional<std::string> batch;
    if (const auto last = partial_.rfind('\n'); last != std::string::npos) {
        const std::string_view complete(partial_.data(), last);
        for (std::size_t start = 0;;) {
            const auto end = complete.find('\n', start);
            append(batch,
                   complete.substr(start, end == std::string_view::npos ? end : end - start));
            if (end == std::string_view::npos) {
                break;
            }
            start = end + 1;
        }
        partial_.erase(0, last + 1);
    }
    if (partial_.size() > kMaxLine) {
        append(batch, partial_);
        partial_.clear();
    }
    return batch;
}

std::optional<std::string> LineSplitter::finish() {
    if (partial_.empty()) {
        return std::nullopt;
    }
    std::optional<std::string> last;
    append(last, partial_);
    partial_.clear();
    return last;
}

} // namespace lunebar::core
