#include "lunebar/app/ipc/text.hpp"

#include <algorithm>
#include <ranges>
#include <string_view>
#include <vector>

namespace lunebar::app::ipc {

namespace {

constexpr std::size_t kErrorCell = 60;

using Row = std::vector<std::string>;

std::string plain(const Json& value) {
    if (value.is_null()) {
        return {};
    }
    return value.is_string() ? value.get<std::string>() : value.dump();
}

std::string inline_text(const Json& value);

std::string joined(const Json& items) {
    std::string text;
    for (const auto& item : items) {
        text += text.empty() ? inline_text(item) : ", " + inline_text(item);
    }
    return text;
}

// A value as one table cell or line: `-` for null, a list comma separated.
std::string inline_text(const Json& value) {
    if (value.is_string()) {
        return value.get<std::string>();
    }
    if (value.is_null()) {
        return "-";
    }
    return value.is_array() ? joined(value) : value.dump();
}

// The member `key` of `object`; null when it is none, as a missing cell is.
Json member(const Json& object, std::string_view key) {
    if (object.is_object() && object.contains(key)) {
        return object[std::string(key)];
    }
    return {};
}

// Characters, not bytes: a UTF-8 continuation byte starts no character.
std::size_t width(std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(
        text, [](char byte) { return (static_cast<unsigned char>(byte) & 0xC0U) != 0x80U; }));
}

std::string cut(std::string_view text, std::size_t characters) {
    std::size_t seen = 0;
    std::size_t end = 0;
    while (end < text.size() && seen < characters) {
        ++end;
        while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
            ++end;
        }
        ++seen;
    }
    return std::string(text.substr(0, end));
}

std::string table(const Row& header, const std::vector<Row>& rows) {
    std::vector<Row> lines{header};
    lines.insert(lines.end(), rows.begin(), rows.end());
    std::vector<std::size_t> widths(header.size(), 0);
    for (const auto& line : lines) {
        for (const auto [index, cell] : std::views::enumerate(line)) {
            widths[static_cast<std::size_t>(index)] =
                std::max(widths[static_cast<std::size_t>(index)], width(cell));
        }
    }
    std::string text;
    for (const auto& line : lines) {
        std::string row;
        for (const auto [index, cell] : std::views::enumerate(line)) {
            const auto cell_width = widths[static_cast<std::size_t>(index)];
            row += index == 0 ? "" : "  ";
            row += cell + std::string(cell_width - width(cell), ' ');
        }
        row.erase(row.find_last_not_of(' ') + 1);
        text += text.empty() ? row : "\n" + row;
    }
    return text;
}

std::string outputs_table(const Json& outputs) {
    std::vector<Row> rows;
    for (const auto& output : outputs) {
        std::string bars;
        for (const auto& bar : member(output, "bars")) {
            const std::string_view hidden =
                member(bar, "visible") == Json(false) ? " (hidden)" : "";
            const auto name = inline_text(member(bar, "name")) + std::string(hidden);
            bars += bars.empty() ? name : ", " + name;
        }
        rows.push_back({inline_text(member(output, "connector")),
                        inline_text(member(output, "make")), inline_text(member(output, "model")),
                        inline_text(member(output, "description")), bars.empty() ? "-" : bars});
    }
    return table({"CONNECTOR", "MAKE", "MODEL", "DESCRIPTION", "BARS"}, rows);
}

std::string last_error(const Json& error) {
    auto text = inline_text(member(error, "text"));
    if (width(text) <= kErrorCell) {
        return text;
    }
    return cut(text, kErrorCell - 1) + "…";
}

Row feed_row(const Json& service, const Json& feed, bool first) {
    return {inline_text(member(service, "name")),
            inline_text(member(feed, "name")),
            inline_text(member(feed, "state")),
            inline_text(member(feed, "readers")),
            inline_text(member(service, "subscribers")),
            first ? last_error(member(service, "last_error")) : "-"};
}

std::string services_table(const Json& services) {
    std::vector<Row> rows;
    for (const auto& service : services) {
        const auto feeds = member(service, "feeds");
        if (!feeds.is_array() || feeds.empty()) {
            rows.push_back(feed_row(service, Json::object(), true));
            continue;
        }
        for (const auto& [index, feed] : std::views::enumerate(feeds)) {
            rows.push_back(feed_row(service, feed, index == 0));
        }
    }
    return table({"SERVICE", "FEED", "STATE", "READERS", "SUBSCRIBERS", "LAST ERROR"}, rows);
}

std::string info_lines(const Json& fields) {
    std::string text;
    for (const auto& [key, value] : fields.items()) {
        const auto line = key + ": " + inline_text(value);
        text += text.empty() ? line : "\n" + line;
    }
    return text;
}

std::string handler_names(const Json& names) {
    std::string text;
    for (const auto& name : names) {
        text += text.empty() ? inline_text(name) : "\n" + inline_text(name);
    }
    return text;
}

} // namespace

std::string text(const Request& request, const Json& result) {
    if (request.command == "outputs" && result.is_array()) {
        return outputs_table(result);
    }
    if (request.command == "services" && result.is_array()) {
        return services_table(result);
    }
    if (request.command == "info" && result.is_object()) {
        return info_lines(result);
    }
    if (request.command == "call" && result.is_array() && request.args.empty()) {
        return handler_names(result);
    }
    return plain(result);
}

} // namespace lunebar::app::ipc
