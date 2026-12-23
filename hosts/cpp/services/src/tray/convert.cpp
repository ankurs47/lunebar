#include "lunebar/services/tray/convert.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <tuple>

namespace lunebar::services::tray {

namespace {

using platform::dbus::property_as;
using platform::dbus::property_text;
using PixmapList = std::vector<std::tuple<gint32, gint32, std::vector<guchar>>>;
using ToolTip = std::tuple<Glib::ustring, PixmapList, Glib::ustring, Glib::ustring>;

std::string lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string trimmed(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

void append_utf8(std::string& out, char32_t code) {
    if (code == 0 || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000)) {
        code = 0xFFFD;
    }
    if (code < 0x80) {
        out.push_back(static_cast<char>(code));
    } else if (code < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (code >> 6)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else if (code < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (code >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (code >> 18)));
        out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
}

// The code point of an entity's body (`amp`, `#8212`, `#x2014`), if it names one.
std::optional<char32_t> entity_code(std::string_view body) {
    struct Named {
        std::string_view name;
        char32_t code;
    };
    static constexpr std::array<Named, 16> named = {{{"amp", U'&'},
                                                     {"lt", U'<'},
                                                     {"gt", U'>'},
                                                     {"quot", U'"'},
                                                     {"apos", U'\''},
                                                     {"nbsp", 0xA0},
                                                     {"copy", 0xA9},
                                                     {"reg", 0xAE},
                                                     {"laquo", 0xAB},
                                                     {"raquo", 0xBB},
                                                     {"middot", 0xB7},
                                                     {"ndash", 0x2013},
                                                     {"mdash", 0x2014},
                                                     {"hellip", 0x2026},
                                                     {"bull", 0x2022},
                                                     {"trade", 0x2122}}};
    if (body.starts_with('#')) {
        const bool hex = body.size() > 1 && (body[1] == 'x' || body[1] == 'X');
        const auto digits = body.substr(hex ? 2 : 1);
        std::uint32_t code = 0;
        const auto [end, error] =
            std::from_chars(digits.data(), digits.data() + digits.size(), code, hex ? 16 : 10);
        if (digits.empty() || error != std::errc{} || end != digits.data() + digits.size()) {
            return std::nullopt;
        }
        return static_cast<char32_t>(code);
    }
    const auto* const found = std::ranges::find(named, body, &Named::name);
    return found == named.end() ? std::nullopt : std::optional(found->code);
}

std::string decode_entities(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        const auto semicolon = text.find(';', at);
        const bool entity =
            text[at] == '&' && semicolon != std::string_view::npos && semicolon - at <= 10;
        const auto code =
            entity ? entity_code(text.substr(at + 1, semicolon - at - 1)) : std::nullopt;
        if (code) {
            append_utf8(out, *code);
            at = semicolon + 1;
        } else {
            out.push_back(text[at++]);
        }
    }
    return out;
}

} // namespace

std::string_view status_of(std::optional<std::string_view> status) {
    const auto name = lower(status.value_or(""));
    if (name == "passive") {
        return "passive";
    }
    return name == "needsattention" ? "attention" : "active";
}

std::optional<std::string> menu_path(const platform::dbus::Properties& properties) {
    auto path = property_as<Glib::DBusObjectPathString>(properties, "Menu");
    std::optional<std::string> text =
        path ? std::optional(std::string(*path)) : property_text(properties, "Menu");
    // Some apps send the path as a plain string.
    if (!text || *text == "/" || *text == "/NO_DBUSMENU" ||
        g_variant_is_object_path(text->c_str()) == 0) {
        return std::nullopt;
    }
    return text;
}

Item item_of(std::string id, const platform::dbus::Properties& properties,
             std::optional<std::string> icon) {
    Item item;
    item.id = std::move(id);
    item.sni_id = property_text(properties, "Id");
    item.title = property_text(properties, "Title").or_else([&] { return item.sni_id; });
    item.icon = std::move(icon);
    item.status = status_of(property_text(properties, "Status"));
    if (const auto found = properties.find("ToolTip"); found != properties.end()) {
        item.tooltip = tooltip_of(found->second);
    }
    item.has_menu = menu_path(properties).has_value();
    item.menu_only = property_as<bool>(properties, "ItemIsMenu").value_or(false);
    return item;
}

std::vector<Pixmap> pixmaps_of(const Glib::VariantBase& value) {
    std::vector<Pixmap> pixmaps;
    if (!value || !value.is_of_type(Glib::Variant<PixmapList>::variant_type())) {
        return pixmaps;
    }
    const auto list = Glib::VariantBase::cast_dynamic<Glib::Variant<PixmapList>>(value).get();
    for (const auto& [width, height, data] : list) {
        const auto wide = static_cast<std::uint64_t>(std::max(width, 0));
        const auto high = static_cast<std::uint64_t>(std::max(height, 0));
        if (wide > 0 && high > 0 && wide * high * 4 == data.size()) {
            pixmaps.push_back({.width = static_cast<std::uint32_t>(wide),
                               .height = static_cast<std::uint32_t>(high),
                               .argb = {data.begin(), data.end()}});
        }
    }
    return pixmaps;
}

IconSource icon_source(const platform::dbus::Properties& properties) {
    const auto pixmaps = [&](const char* name) {
        const auto found = properties.find(name);
        return found == properties.end() ? std::vector<Pixmap>{} : pixmaps_of(found->second);
    };
    const bool attention = status_of(property_text(properties, "Status")) == "attention";
    IconSource source;
    auto name = property_text(properties, "AttentionIconName");
    auto drawn = pixmaps("AttentionIconPixmap");
    if (attention && (name || !drawn.empty())) {
        source.name = std::move(name);
        source.pixmaps = std::move(drawn);
    } else {
        source.name = property_text(properties, "IconName");
        source.pixmaps = pixmaps("IconPixmap");
    }
    source.theme_path = property_text(properties, "IconThemePath");
    return source;
}

std::string plain_text(std::string_view text) {
    std::string stripped;
    for (;;) {
        const auto start = text.find('<');
        stripped.append(text.substr(0, start));
        if (start == std::string_view::npos) {
            text = {};
            break;
        }
        const auto end = text.find('>', start);
        if (end == std::string_view::npos) {
            text = text.substr(start);
            break;
        }
        const auto tag = lower(trimmed(std::string(text.substr(start + 1, end - start - 1))));
        if (tag.starts_with("br")) {
            stripped.push_back('\n');
        }
        text = text.substr(end + 1);
    }
    stripped.append(text);
    return decode_entities(stripped);
}

std::optional<std::string> tooltip_of(const Glib::VariantBase& value) {
    if (!value || !value.is_of_type(Glib::Variant<ToolTip>::variant_type())) {
        return std::nullopt;
    }
    const auto tooltip = Glib::VariantBase::cast_dynamic<Glib::Variant<ToolTip>>(value).get();
    // Qt apps put markup and entities in the title too.
    const auto first = trimmed(plain_text(std::get<2>(tooltip).raw()));
    const auto second = trimmed(plain_text(std::get<3>(tooltip).raw()));
    std::vector<std::string> parts;
    for (const auto* const part : {&first, &second}) {
        if (!part->empty() && (parts.empty() || parts.front() != *part)) {
            parts.push_back(*part);
        }
    }
    if (parts.empty()) {
        return std::nullopt;
    }
    return parts.size() == 1 ? parts.front() : parts.front() + "\n" + parts.back();
}

} // namespace lunebar::services::tray
