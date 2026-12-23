#include "lunebar/platform/png.hpp"
#include "lunebar/services/tray/convert.hpp"
#include "lunebar/services/tray/icons.hpp"
#include "lunebar/services/tray/layout.hpp"
#include "lunebar/services/tray/registry.hpp"
#include "lunebar/testing/temp_dir.hpp"

#include <glibmm/variant.h>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>

using lunebar::platform::dbus::Properties;
using lunebar::testing::TempDir;
using namespace lunebar::services::tray;

namespace {

namespace fs = std::filesystem;
using PixmapList = std::vector<std::tuple<gint32, gint32, std::vector<guchar>>>;
using ToolTip = std::tuple<Glib::ustring, PixmapList, Glib::ustring, Glib::ustring>;

template <typename T> Glib::VariantBase of(const T& value) {
    return Glib::Variant<T>::create(value);
}

Glib::VariantBase text(const char* value) {
    return of(Glib::ustring(value));
}

Pixmap pixmap(std::uint32_t size) {
    return {.width = size,
            .height = size,
            .argb = std::vector<std::uint8_t>(std::size_t{size} * size * 4, 0xFF)};
}

IconSource pixels_only(std::uint32_t size) {
    IconSource source;
    source.pixmaps = {pixmap(size)};
    return source;
}

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::optional<std::string> tip(const char* title, const char* description) {
    return tooltip_of(
        of(ToolTip{"", PixmapList{}, Glib::ustring(title), Glib::ustring(description)}));
}

// A layout in GVariant's text format, typed as dbusmenu's `(ia{sv}av)`.
Glib::VariantBase layout(const char* source) {
    GError* error = nullptr;
    const auto type = Glib::VariantType("(ia{sv}av)");
    auto* const parsed = g_variant_parse(type.gobj(), source, nullptr, nullptr, &error);
    REQUIRE(parsed != nullptr);
    return Glib::VariantBase(parsed, false);
}

Glib::VariantBase object_path(const char* path) {
    return of(Glib::DBusObjectPathString(path));
}

} // namespace

TEST_CASE("registrations name a bus name and a path", "[tray]") {
    const auto parsed = [](std::string_view arg) { return parse_registration(":1.7", arg); };
    CHECK(parsed("/org/ayatana/NotificationItem/x") ==
          Address{":1.7", "/org/ayatana/NotificationItem/x"});
    CHECK(parsed("org.kde.StatusNotifierItem-5-1") ==
          Address{"org.kde.StatusNotifierItem-5-1", std::string(kDefaultPath)});
    CHECK(parsed(":1.9/Item") == Address{":1.9", "/Item"});
    CHECK_FALSE(parsed(""));
    CHECK_FALSE(parsed("/"));
    CHECK_FALSE(parsed("not a name"));
    CHECK_FALSE(parsed("org.x/bad//path"));
    CHECK_FALSE(parsed("org.x/trailing/"));
    CHECK_FALSE(parsed("/bad path"));
}

TEST_CASE("ids split back into their address", "[tray]") {
    CHECK(split_id(id_of({":1.7", std::string(kDefaultPath)})) ==
          Address{":1.7", std::string(kDefaultPath)});
    CHECK_FALSE(split_id("/no/name"));
    CHECK_FALSE(split_id("noname"));
}

TEST_CASE("items are listed once and go with their name", "[tray]") {
    Registry registry;
    CHECK(registry.add("a/x", "a"));
    CHECK_FALSE(registry.add("a/x", "a"));
    CHECK(registry.add("b/x", "b"));
    CHECK(registry.add("a/y", "a"));
    CHECK(registry.remove_name("a") == std::vector<std::string>{"a/x", "a/y"});
    CHECK(registry.ids() == std::vector<std::string>{"b/x"});
}

TEST_CASE("the title falls back to the id and empty strings are none", "[tray]") {
    const Properties properties = {{"Title", text("")}, {"Id", text("steam")}};
    const auto item = item_of("x", properties, std::nullopt);
    CHECK(item.title == "steam");
    CHECK(item.sni_id == "steam");
    CHECK(item.status == "active");
    CHECK_FALSE(item.has_menu);
    CHECK_FALSE(item.menu_only);
}

TEST_CASE("menu paths that mean none are no menu", "[tray]") {
    for (const auto* none : {"/", "/NO_DBUSMENU"}) {
        CHECK_FALSE(menu_path({{"Menu", object_path(none)}}));
    }
    CHECK(menu_path({{"Menu", object_path("/MenuBar")}}) == "/MenuBar");
    CHECK(menu_path({{"Menu", text("/m")}}) == "/m");
    CHECK_FALSE(menu_path({{"Menu", text("not a path")}}));
    CHECK(item_of("x", {{"Menu", object_path("/m")}, {"ItemIsMenu", of(true)}}, std::nullopt)
              .menu_only);
}

TEST_CASE("statuses are named in any case", "[tray]") {
    CHECK(status_of("NeedsAttention") == "attention");
    CHECK(status_of("passive") == "passive");
    CHECK(status_of("weird") == "active");
    CHECK(status_of(std::nullopt) == "active");
}

TEST_CASE("the attention icon is used only while needed and present", "[tray]") {
    Properties base = {{"IconName", text("app")},
                       {"AttentionIconName", text("app-alert")},
                       {"IconThemePath", text("/opt/app/icons")}};
    CHECK(icon_source(base).name == "app");
    auto needs = base;
    needs.insert_or_assign("Status", text("NeedsAttention"));
    const auto source = icon_source(needs);
    CHECK(source.name == "app-alert");
    CHECK(source.theme_path == "/opt/app/icons");
    needs.erase("AttentionIconName");
    CHECK(icon_source(needs).name == "app");
}

TEST_CASE("malformed pixmaps are left out", "[tray]") {
    const PixmapList list = {{2, 2, std::vector<guchar>(16)},
                             {2, 2, std::vector<guchar>(3)},
                             {-1, 1, {}},
                             {INT32_MAX, INT32_MAX, std::vector<guchar>(4)}};
    const auto found = pixmaps_of(of(list));
    REQUIRE(found.size() == 1);
    CHECK(found[0].width == 2);
    CHECK(found[0].height == 2);
    CHECK(pixmaps_of(text("not pixmaps")).empty());
}

TEST_CASE("tooltips are plain text", "[tray]") {
    CHECK(tip("Discord", "") == "Discord");
    CHECK_FALSE(tip("", ""));
    CHECK(tip("Mail", "<b>3</b> unread<br/>a &amp; b") == "Mail\n3 unread\na & b");
    CHECK(tip("Same", "Same") == "Same");
    CHECK(tip("<b>Tom&apos;s</b>", "") == "Tom's");
    CHECK(tip("", "only a description") == "only a description");
    CHECK_FALSE(tooltip_of(text("not a tooltip")));
}

TEST_CASE("named and numeric entities are decoded", "[tray]") {
    CHECK(plain_text("a&nbsp;&mdash;&#8212;&#x2014;b") == "a\u00a0\u2014\u2014\u2014b");
    CHECK(plain_text("&lt;br&gt; &amp;amp;") == "<br> &amp;");
    CHECK(plain_text("&unknown; & &#xZZ; <open") == "&unknown; & &#xZZ; <open");
    CHECK(plain_text("<br>x") == "\nx");
}

TEST_CASE("the smallest big enough pixmap is picked, else the widest", "[tray]") {
    const std::vector<Pixmap> list = {pixmap(16), pixmap(64), pixmap(48), pixmap(128)};
    CHECK(best_pixmap(list)->width == 48);
    const std::vector<Pixmap> small = {pixmap(16), pixmap(22)};
    CHECK(best_pixmap(small)->width == 22);
    CHECK(best_pixmap({}) == nullptr);
}

TEST_CASE("names resolve through the app's folder, then the theme, then pixels", "[tray]") {
    TempDir dir;
    dir.write("hicolor/48x48/apps/discord.png", "png");
    const auto out = dir.path() / "out";
    const auto source = [&](const char* name, std::vector<Pixmap> pixmaps) {
        return IconSource{
            .name = name, .theme_path = dir.path().string(), .pixmaps = std::move(pixmaps)};
    };
    const auto found = resolve_icon(source("discord", {}), false, out);
    REQUIRE(found);
    CHECK(found->ends_with("hicolor/48x48/apps/discord.png"));
    CHECK(resolve_icon(source("firefox", {pixmap(2)}), true, out) == "firefox");
    CHECK(resolve_icon(source("missing", {}), false, out) == "missing");
    CHECK(resolve_icon(source("/abs/icon.png", {}), false, out) == "/abs/icon.png");
}

TEST_CASE("pixels are written once, named after their content", "[tray]") {
    TempDir dir;
    const auto source = pixels_only(2);
    const auto first = resolve_icon(source, false, dir.path());
    REQUIRE(first);
    CHECK(first->ends_with(".png"));
    CHECK(fs::is_regular_file(*first));
    CHECK(resolve_icon(source, false, dir.path()) == first);
    const auto other = pixels_only(3);
    CHECK(resolve_icon(other, false, dir.path()) != first);
    for (const auto& entry : fs::directory_iterator(dir.path())) {
        CHECK(entry.path().extension() == ".png");
    }
    CHECK(read(*first) == lunebar::platform::encode_png(2, 2, pixmap(2).argb));
}

TEST_CASE("only the folders of bars no longer running are cleared", "[tray]") {
    TempDir root;
    root.write("100/a.png", "png");
    root.write("200/a.png", "png");
    root.write("not-a-pid/a.png", "png");
    clear_stale_icons(root.path(), [](unsigned pid) { return pid == 100; });
    CHECK(fs::exists(root.path() / "100/a.png"));
    CHECK_FALSE(fs::exists(root.path() / "200"));
    CHECK(fs::exists(root.path() / "not-a-pid"));
    CHECK(folder_of(root.path(), 7) == root.path() / "7");
    CHECK(process_runs(static_cast<unsigned>(getpid())));
}

TEST_CASE("mnemonics are taken out", "[tray]") {
    CHECK(without_mnemonics("_Quit") == "Quit");
    CHECK(without_mnemonics("snake__case") == "snake_case");
    CHECK(without_mnemonics("plain") == "plain");
}

TEST_CASE("entries have defaults and hidden ones are left out", "[tray]") {
    TempDir dir;
    const auto root = layout(R"(
        (0, {'children-display': <'submenu'>}, [
            <(1, {'label': <'_Open'>}, @av [])>,
            <(2, {'type': <'separator'>}, @av [])>,
            <(3, {'label': <'Hidden'>, 'visible': <false>}, @av [])>,
            <(4, {'label': <'Mute'>, 'toggle-type': <'checkmark'>, 'toggle-state': <1>,
                  'enabled': <false>, 'icon-name': <'audio-volume-muted'>}, @av [])>,
            <(5, {'label': <'More'>}, [<(6, @a{sv} {}, @av [])>])>,
            <(7, {'children-display': <'submenu'>}, @av [])>
        ]))");
    const auto entries = layout_children(root, dir.path());
    REQUIRE(entries.size() == 5);
    MenuEntry open;
    open.id = 1;
    open.label = "Open";
    CHECK(entries[0] == open);
    CHECK(entries[1].separator);
    CHECK(entries[2].id == 4);
    CHECK(entries[2].toggle == "check");
    CHECK(entries[2].checked);
    CHECK_FALSE(entries[2].enabled);
    CHECK(entries[2].icon == "audio-volume-muted");
    CHECK(entries[3].submenu);
    CHECK(entries[3].children.size() == 1);
    CHECK(entries[4].submenu);
    CHECK(entries[4].children.empty());
}

TEST_CASE("icon data is written as a file", "[tray]") {
    TempDir dir;
    const auto root = layout(R"(
        (0, @a{sv} {}, [<(1, {'icon-data': <@ay [0x01, 0x02, 0x03]>}, @av [])>]))");
    const auto entries = layout_children(root, dir.path());
    REQUIRE(entries.size() == 1);
    REQUIRE(entries[0].icon);
    CHECK(read(*entries[0].icon) == std::string("\x01\x02\x03", 3));
}

TEST_CASE("something that isn't a layout has no entries", "[tray]") {
    TempDir dir;
    CHECK(layout_children(text("nope"), dir.path()).empty());
}
