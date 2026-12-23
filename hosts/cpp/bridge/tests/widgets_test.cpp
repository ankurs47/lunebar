#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/engine/quickjs_engine.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/testing/fake_apps.hpp"
#include "lunebar/testing/fake_file_watcher.hpp"
#include "lunebar/testing/fake_http_client.hpp"
#include "lunebar/testing/fake_process_executor.hpp"
#include "lunebar/testing/fake_scheduler.hpp"
#include "lunebar/testing/fake_secret_files.hpp"
#include "lunebar/testing/fake_socket_connector.hpp"
#include "lunebar/testing/fake_websocket_client.hpp"

#include "widget_resource.hpp"

#include <gdkmm/memorytexture.h>
#include <glibmm/bytes.h>
#include <gtkmm/image.h>
#include <gtkmm/picture.h>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <map>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

using namespace lunebar;
using bridge::Bridge;
using bridge::Options;
using bridge::Registrar;
using contract::Value;

namespace {

// JS builds widgets through the generated host functions, and reports what it sees.
constexpr contract::EmbeddedFile kFiles[] = {
    {"t/build.js",
     "const box = __host.widget('box');\n"
     "const a = __host.widget('label'), b = __host.widget('label'), c = __host.widget('label');\n"
     "__host.set(a, 'label', 'A'); __host.set(b, 'label', 'B'); __host.set(c, 'label', 'C');\n"
     "__host.classes(a, ['hot', 'big'], []); __host.classes(a, [], ['big']);\n"
     "__host.place(box, a, 0); __host.place(box, b, a); __host.place(box, c, b);\n"
     "const names = () => __host.inspect(box).children.map(w => w.text).join('');\n"
     "__host.record(names());\n"
     "__host.place(box, c, 0);\n"
     "__host.record(names());\n"
     "__host.record(JSON.stringify(__host.inspect(box).children[1].classes));\n"
     "__host.record(JSON.stringify(__host.inspect(box).children.map(w => w.id === a)));\n"
     "__host.record(__host.get(a, 'label'));\n"
     "__host.free(b);\n"
     "__host.record(names());\n"
     "__host.record(String(__host.get(b, 'label')));\n"
     "__host.record(JSON.stringify(__host.handle_counts()));\n"
     "__host.free(box); __host.free(a); __host.free(c);\n"
     "__host.record(JSON.stringify(__host.handle_counts()));\n"},
    {"t/events.js",
     "__host.set_dispatch((id, kind, payload) => "
     "__host.record(`${id}:${kind}:${JSON.stringify(payload)}`));\n"
     "const button = __host.widget('button'), toggle = __host.widget('switch');\n"
     "const scale = __host.widget('scale'), label = __host.widget('label');\n"
     "__host.connect(button, 'clicked', 1);\n"
     "const second = __host.connect(button, 'clicked', 2);\n"
     "__host.emit(button, 'clicked', null);\n"
     "__host.free(second);\n"
     "__host.emit(button, 'clicked', null);\n"
     "__host.connect(toggle, 'toggle', 3);\n__host.emit(toggle, 'toggle', null);\n"
     "__host.set(scale, 'adjustment.upper', 100);\n"
     "__host.connect(scale, 'change', 4);\n__host.emit(scale, 'change', 150);\n"
     "__host.connect(label, 'notify::label', 5);\n__host.set(label, 'label', 'x');\n"
     "__host.record(JSON.stringify(__host.handle_counts()));\n"
     "const grid = __host.widget('grid'), cell = __host.widget('label');\n"
     "__host.invoke(grid, 'attach', cell, 1, 2, 0);\n"
     "__host.record(JSON.stringify(__host.inspect(grid).children[0].cell));\n"
     "__host.invoke(grid, 'attach', cell, 3, 0, 2);\n"
     "__host.record(JSON.stringify(__host.inspect(grid).children[0].cell));\n"
     "const grab = f => { try { f(); } catch (e) { __host.record(`${e.name}: ${e.message}`); } };\n"
     "grab(() => __host.connect(label, 'clicked', 6));\n"
     "grab(() => __host.connect(label, 'wiggle', 6));\n"
     "grab(() => __host.emit(label, 'wiggle', null));\n"
     "grab(() => __host.emit(scale, 'change', 'far'));\n"
     "grab(() => __host.invoke(label, 'attach', cell, 0, 0, 1));\n"},
    {"t/picture.js", "const pic = __host.widget('picture');\n__host.keep_picture(pic);\n"
                     "__host.set(pic, 'file', __host.path('small'));\n"},
    {"t/picture_replace.js", "const pic = __host.widget('picture');\n__host.keep_picture(pic);\n"
                             "__host.set(pic, 'file', __host.path('big'));\n"
                             "__host.set(pic, 'file', __host.path('small'));\n"},
    {"t/picture_clear.js",
     "const pic = __host.widget('picture');\n__host.keep_picture(pic);\n"
     "__host.set(pic, 'file', __host.path('small'));\n__host.set(pic, 'file', null);\n"},
    {"t/picture_bad.js",
     "const pic = __host.widget('picture');\n__host.keep_picture(pic);\n"
     "try { __host.set(pic, 'file', 5); } catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"
     "try { __host.set(pic, 'file', '/a.png\\0ignored'); } catch (e) {\n"
     "  __host.record(`${e.name}: ${e.message}`); }\n"
     "__host.set(pic, 'file', '/no/such/cover.png');\n"},
    {"t/picture_freed.js", "const pic = __host.widget('picture');\n"
                           "__host.set(pic, 'file', __host.path('small'));\n__host.free(pic);\n"},
    {"t/icon_theme.js", "const img = __host.widget('image');\n__host.keep_image(img);\n"
                        "__host.show_icon(img, 'theme', 'lunebar-alert-symbolic');\n"},
    {"t/icon_none.js", "const img = __host.widget('image');\n__host.keep_image(img);\n"
                       "__host.show_icon(img, 'theme', 'lunebar-alert-symbolic');\n"
                       "__host.show_icon(img, 'none', null);\n"},
    {"t/icon_glyph.js", "const img = __host.widget('image');\n__host.keep_image(img);\n"
                        "__host.show_icon(img, 'glyph', 0xF408);\n"
                        "__host.record(typeof __host.glyph_covered(0xF408));\n"},
    {"t/icon_bad.js",
     "const img = __host.widget('image'), label = __host.widget('label');\n"
     "const grab = f => { try { f(); } catch (e) { __host.record(`${e.name}: ${e.message}`); } };\n"
     "grab(() => __host.show_icon(img, 'theme', 5));\n"
     "grab(() => __host.show_icon(img, 'glyph', 'x'));\n"
     "grab(() => __host.show_icon(img, 'glyph', -1));\n"
     "grab(() => __host.show_icon(img, 'wiggle', null));\n"
     "grab(() => __host.show_icon(label, 'none', null));\n"
     "grab(() => __host.show_icon(99, 'none', null));\n"},
    {"t/icon_app.js", "const img = __host.widget('image');\n__host.keep_image(img);\n"
                      "__host.show_icon(img, 'app', 'firefox');\n"},
    {"t/icon_app_replaced.js", "const img = __host.widget('image');\n__host.keep_image(img);\n"
                               "__host.show_icon(img, 'app', 'firefox');\n"
                               "__host.show_icon(img, 'theme', 'lunebar-alert-symbolic');\n"},
    {"t/icon_app_freed.js", "const img = __host.widget('image');\n"
                            "__host.show_icon(img, 'app', 'firefox');\n__host.free(img);\n"},
    {"t/errors.js",
     "const label = __host.widget('label');\n"
     "const grab = f => { try { f(); } catch (e) { __host.record(`${e.name}: ${e.message}`); } };\n"
     "grab(() => __host.widget('nope'));\n"
     "grab(() => __host.set(label, 'wrap', 'yes'));\n"
     "grab(() => __host.set(99, 'wrap', true));\n"
     "const other = __host.widget('label');\n"
     "grab(() => __host.place(label, other, 0));\n"
     "__host.place(99, label, 0);\n"
     "const box = __host.widget('box');\n"
     "const first = __host.widget('label');\n"
     "const outsider = __host.widget('label');\n"
     "__host.place(box, first, 0);\n"
     "grab(() => __host.place(box, other, outsider));\n"
     "grab(() => __host.place(box, first, first));\n"
     "__host.free(outsider);\n"
     "grab(() => __host.place(box, other, outsider));\n"
     "__host.set(first, 'tooltip_text', 'tip');\n"
     "__host.record(__host.inspect(first).tooltip + __host.inspect(first).tooltip);\n"
     "__host.record(JSON.stringify(__host.inspect(box).children.length));\n"
     "for (const handle of [other, first, box, label]) __host.free(handle);\n"},
};

struct Fixture {
    /// Paths the JS under test can ask for, by name.
    std::map<std::string, std::string> paths;
    std::uint32_t picture = 0;
    std::uint32_t image = 0;
    testing::FakeScheduler scheduler;
    testing::FakeProcessExecutor processes{scheduler};
    core::ThreadPool pool{1};
    testing::FakeFileWatcher watcher;
    testing::FakeSecretFiles secret_files;
    const std::shared_ptr<testing::FakeAppSource> shared_app_source =
        std::make_shared<testing::FakeAppSource>();
    testing::FakeAppSource& app_source = *shared_app_source;
    core::AppIndex apps{shared_app_source, pool, scheduler};
    testing::FakeAppLauncher launcher;
    services::Registry services;
    platform::dbus::Buses buses;
    testing::FakeSocketConnector sockets;
    testing::FakeHttpClient http;
    testing::FakeWebSocketClient websockets;
    std::ostringstream out;
    std::ostringstream err;
    std::vector<std::string> records;
    std::shared_ptr<Bridge> bridge;

    Fixture() {
        bridge = Bridge::start(Options{
            .scheduler = scheduler,
            .processes = processes,
            .pool = pool,
            .watcher = watcher,
            .sockets = sockets,
            .http = http,
            .websockets = websockets,
            .keyring = nullptr,
            .secret_files = secret_files,
            .apps = apps,
            .launcher = launcher,
            .services = services,
            .buses = buses,
            .info = {},
            .files = kFiles,
            .make_engine =
                [](contract::EngineHost& host) { return engine::make_quickjs_engine(host); },
            .on_exit = [](int) {},
            .register_functions =
                [this](Registrar& registrar) {
                    registrar.register_function("record", [this](std::span<const Value> raw) {
                        records.push_back(contract::Args("record", raw).string(0));
                        return Value();
                    });
                    registrar.register_function("path", [this](std::span<const Value> raw) {
                        return Value(paths.at(contract::Args("path", raw).string(0)));
                    });
                    registrar.register_function("keep_picture", [this](std::span<const Value> raw) {
                        picture = contract::Args("keep_picture", raw).u32(0);
                        return Value();
                    });
                    registrar.register_function("keep_image", [this](std::span<const Value> raw) {
                        image = contract::Args("keep_image", raw).u32(0);
                        return Value();
                    });
                },
            .out = out,
            .err = err,
        });
    }

    /// The width of the image the kept picture shows now: 0 when it shows none.
    [[nodiscard]] int picture_width() const {
        const auto* widget = bridge->handles().get_as<bridge::WidgetResource>(picture);
        REQUIRE(widget != nullptr);
        const auto paintable = dynamic_cast<Gtk::Picture&>(widget->widget()).get_paintable();
        return paintable == nullptr ? 0 : paintable->get_intrinsic_width();
    }

    [[nodiscard]] Gtk::Image& kept_image() const {
        const auto* widget = bridge->handles().get_as<bridge::WidgetResource>(image);
        REQUIRE(widget != nullptr);
        return dynamic_cast<Gtk::Image&>(widget->widget());
    }

    /// The icon name the kept image shows: empty when it shows no named icon.
    [[nodiscard]] std::string image_icon() const { return kept_image().get_icon_name(); }

    /// Runs what the pool finished until nothing more arrives.
    void settle() {
        while (scheduler.wait_and_drain(std::chrono::milliseconds(300))) {
        }
    }

    void import_ok(std::string_view specifier) {
        const auto result = bridge->import(specifier);
        INFO((result ? std::string() : result.error().describe()));
        REQUIRE(result);
    }
};

} // namespace

TEST_CASE("widgets are built, classed and placed in order, and freeing one takes it out",
          "[ui][widgets]") {
    Fixture f;
    f.import_ok("lunebar:/t/build.js");
    REQUIRE(f.records.size() == 9);
    CHECK(f.records[0] == "ABC");
    CHECK(f.records[1] == "CAB");
    CHECK(f.records[2].contains("hot"));
    CHECK_FALSE(f.records[2].contains("big"));
    CHECK(f.records[3] == "[false,true,false]");
    CHECK(f.records[4] == "A");
    CHECK(f.records[5] == "CA");
    CHECK(f.records[6] == "null");
    CHECK(f.records[7] == R"({"widgets":3})");
    CHECK(f.records[8] == "{}");
    CHECK(f.bridge->handles().live_count() == 0);
}

TEST_CASE("widget events are delivered, a freed connection is silent, and methods act",
          "[ui][widgets]") {
    Fixture f;
    f.import_ok("lunebar:/t/events.js");
    const std::vector<std::string> expected{
        "1:event:null",
        "2:event:null",
        "1:event:null",
        "3:event:true",
        "4:event:100",
        "5:event:null",
        R"({"handlers":4,"widgets":4})",
        R"({"column":1,"row":2,"width":1})",
        R"({"column":3,"row":0,"width":2})",
        "TypeError: connect: clicked: not a button",
        "TypeError: connect: no event 'wiggle'",
        "TypeError: emit: can't emit 'wiggle'",
        "TypeError: emit: argument 3: expected a number, got a string",
        "TypeError: invoke: GtkLabel has no method 'attach'",
    };
    CHECK(f.records == expected);
    // The script leaves its handlers and widgets live; shutting down must release every one,
    // each connection's reference on its widget included.
    CHECK(f.bridge->handles().live_count() > 0);
    f.bridge->shutdown();
    CHECK(f.bridge->handles().live_count() == 0);
}

namespace {

// A square PNG `side` pixels wide.
std::string write_png(const std::filesystem::path& dir, int side) {
    const std::vector<unsigned char> pixels(static_cast<std::size_t>(side * side * 4), 200);
    const auto bytes = Glib::Bytes::create(pixels.data(), pixels.size());
    const auto texture = Gdk::MemoryTexture::create(
        side, side, Gdk::MemoryTexture::Format::R8G8B8A8, bytes, static_cast<gsize>(side) * 4);
    const auto path = (dir / (std::to_string(side) + ".png")).string();
    REQUIRE(texture->save_to_png(path));
    return path;
}

struct PictureFiles {
    std::filesystem::path dir =
        std::filesystem::temp_directory_path() / ("lunebar-pictures-" + std::to_string(::getpid()));
    PictureFiles() { std::filesystem::create_directories(dir); }
    ~PictureFiles() { std::filesystem::remove_all(dir); }
    PictureFiles(const PictureFiles&) = delete;
    PictureFiles& operator=(const PictureFiles&) = delete;

    void give(Fixture& f) const {
        f.paths = {{"small", write_png(dir, 8)}, {"big", write_png(dir, 16)}};
    }
};

} // namespace

TEST_CASE("a picture's file is decoded off the main thread and shown when ready", "[ui][widgets]") {
    const PictureFiles files;
    Fixture f;
    files.give(f);
    f.import_ok("lunebar:/t/picture.js");
    CHECK(f.picture_width() == 0); // not at once
    f.settle();
    CHECK(f.picture_width() == 8);
}

TEST_CASE("of two loads for a picture the newer wins, and null empties it", "[ui][widgets]") {
    const PictureFiles files;
    Fixture f;
    files.give(f);
    f.import_ok("lunebar:/t/picture_replace.js");
    f.settle();
    CHECK(f.picture_width() == 8);

    Fixture cleared;
    files.give(cleared);
    cleared.import_ok("lunebar:/t/picture_clear.js");
    cleared.settle();
    CHECK(cleared.picture_width() == 0);
}

TEST_CASE("a bad or missing picture file is a TypeError or an empty picture", "[ui][widgets]") {
    Fixture f;
    f.import_ok("lunebar:/t/picture_bad.js");
    f.settle();
    CHECK(f.records ==
          std::vector<std::string>{"TypeError: set: GtkPicture.file: expected a path or URI",
                                   "TypeError: set: GtkPicture.file can't hold a NUL character"});
    CHECK(f.picture_width() == 0);
}

TEST_CASE("a picture freed while its file loads is left alone", "[ui][widgets]") {
    const PictureFiles files;
    Fixture f;
    files.give(f);
    f.import_ok("lunebar:/t/picture_freed.js");
    f.settle();
    CHECK(f.bridge->handles().live_count() == 0);
}

TEST_CASE("show_icon shows a theme icon, a glyph, or nothing", "[ui][icons]") {
    Fixture theme;
    theme.import_ok("lunebar:/t/icon_theme.js");
    CHECK(theme.image_icon() == "lunebar-alert-symbolic");

    Fixture none;
    none.import_ok("lunebar:/t/icon_none.js");
    CHECK(none.kept_image().get_storage_type() == Gtk::Image::Type::EMPTY);

    Fixture glyph;
    glyph.import_ok("lunebar:/t/icon_glyph.js");
    CHECK(glyph.kept_image().get_storage_type() == Gtk::Image::Type::PAINTABLE);
    CHECK(glyph.records == std::vector<std::string>{"boolean"});
}

TEST_CASE("a bad show_icon is a TypeError", "[ui][icons]") {
    Fixture f;
    f.import_ok("lunebar:/t/icon_bad.js");
    CHECK(f.records ==
          std::vector<std::string>{
              "TypeError: show_icon: argument 3: expected a string, got a number",
              "TypeError: show_icon: argument 3: expected a whole number, got a string",
              "TypeError: show_icon: not a codepoint",
              "TypeError: show_icon: no kind 'wiggle'",
              "TypeError: show_icon: GtkLabel isn't an image",
              "TypeError: show_icon: no widget 99",
          });
}

TEST_CASE("an app's icon is generic until the apps are read, then the entry's", "[ui][icons]") {
    Fixture f;
    f.app_source.set({{.id = "firefox",
                       .name = "Firefox",
                       .icon = "lunebar-alert-symbolic",
                       .wm_class = std::nullopt,
                       .actions = {}}});
    f.import_ok("lunebar:/t/icon_app.js");
    CHECK(f.image_icon() == "lunebar-app_generic-symbolic");
    f.settle();
    CHECK(f.image_icon() == "lunebar-alert-symbolic");
}

TEST_CASE("an app icon whose apps fail to read stops waiting", "[ui][icons]") {
    Fixture f;
    f.app_source.fail(core::Error::failed("no applications folder"));
    f.import_ok("lunebar:/t/icon_app.js");
    CHECK(f.bridge->waiting_app_icons() == 1);
    f.settle();
    // The image keeps the generic icon, and nothing is left waiting for a read that is over.
    CHECK(f.image_icon() == "lunebar-app_generic-symbolic");
    CHECK(f.bridge->waiting_app_icons() == 0);
}

TEST_CASE("a later show_icon replaces a pending app, and a freed image is left alone",
          "[ui][icons]") {
    Fixture replaced;
    replaced.import_ok("lunebar:/t/icon_app_replaced.js");
    replaced.settle();
    CHECK(replaced.image_icon() == "lunebar-alert-symbolic");

    Fixture freed;
    freed.import_ok("lunebar:/t/icon_app_freed.js");
    freed.settle();
    CHECK(freed.bridge->handles().live_count() == 0);
}

TEST_CASE("a bad widget call is a TypeError, and a freed widget is ignored", "[ui][widgets]") {
    Fixture f;
    f.import_ok("lunebar:/t/errors.js");
    REQUIRE(f.records.size() == 9);
    CHECK(f.records[0] == "TypeError: widget: no widget type 'nope'");
    CHECK(f.records[1] == "TypeError: set: GtkLabel.wrap: expected true or false, got a string");
    CHECK(f.records[2] == "TypeError: set: no widget 99");
    CHECK(f.records[3] == "TypeError: place: children don't go in a GtkLabel");
    // An `after` that is not in the box, or is the child itself, or was freed, throws before the
    // child moves.
    CHECK(f.records[4] == "TypeError: place: `after` is not a child of the container");
    CHECK(f.records[5] == "TypeError: place: a widget can't go after itself");
    CHECK(f.records[6] == "TypeError: place: `after` was freed");
    // The tooltip is lent by GTK: reading it twice must not free it.
    CHECK(f.records[7] == "tiptip");
    CHECK(f.records[8] == "1");
    CHECK(f.bridge->handles().live_count() == 0);
}
