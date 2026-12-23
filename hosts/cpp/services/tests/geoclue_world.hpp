#pragma once

// A GeoClue on a private bus for the location tests: a manager handing out one client, which
// answers `Start` as the test says, and a location the test moves.

#include "lunebar/fakes/fake_object.hpp"
#include "lunebar/fakes/private_bus.hpp"
#include "lunebar/platform/dbus/names.hpp"

#include "../../platform/tests/test_context.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace lunebar::testing {

inline constexpr auto kGeoClue = "org.freedesktop.GeoClue2";
inline constexpr auto kClientPath = "/org/freedesktop/GeoClue2/Client/1";
inline constexpr auto kLocationPath = "/org/freedesktop/GeoClue2/Location/1";

class GeoClue {
public:
    GeoClue(const TestContext& loop, const platform::dbus::Connection& server)
        : manager_(server, "/org/freedesktop/GeoClue2/Manager", kManagerXml),
          client_(server, kClientPath, kClientXml), location_(server, kLocationPath, kLocationXml),
          owner_(server, kGeoClue, [this](bool held) { owned_ = held; }) {
        manager_.reply("GetClient", std::string("(objectpath '") + kClientPath + "',)");
        (void)loop.pump([this] { return owned_; });
    }

    /// `Start` waits for `release_start`.
    void hold_start() { client_.hold("Start"); }
    void release_start() { client_.release("Start"); }
    /// `Start` fails as GeoClue does for an app it doesn't allow and no agent asked about.
    void refuse_start() {
        client_.reply_error("Start", "org.freedesktop.DBus.Error.AccessDenied",
                            "'lunebar' disallowed, no agent for UID 1000");
    }

    /// Moves to a new location and says so.
    void move_to(double latitude, double longitude, double accuracy) {
        location_.set_property("Latitude", std::to_string(latitude), false);
        location_.set_property("Longitude", std::to_string(longitude), false);
        location_.set_property("Accuracy", std::to_string(accuracy), false);
        client_.emit_signal("LocationUpdated",
                            std::string("(objectpath '/', objectpath '") + kLocationPath + "')");
    }

    [[nodiscard]] int starts() const { return count("Start"); }
    [[nodiscard]] int stops() const { return count("Stop"); }
    /// Whether the client was told `property` is `value` (GVariant text).
    [[nodiscard]] bool was_set(const std::string& property, const std::string& value) const {
        const auto calls = client_.calls();
        return std::ranges::find(calls, "set " + property + " " + value) != calls.end();
    }

private:
    static constexpr auto kManagerXml = R"(<node>
  <interface name="org.freedesktop.GeoClue2.Manager">
    <method name="GetClient"><arg type="o" direction="out"/></method>
  </interface>
</node>)";
    static constexpr auto kClientXml = R"(<node>
  <interface name="org.freedesktop.GeoClue2.Client">
    <method name="Start"/>
    <method name="Stop"/>
    <signal name="LocationUpdated"><arg type="o"/><arg type="o"/></signal>
    <property name="DesktopId" type="s" access="readwrite"/>
    <property name="RequestedAccuracyLevel" type="u" access="readwrite"/>
    <property name="DistanceThreshold" type="u" access="readwrite"/>
  </interface>
</node>)";
    static constexpr auto kLocationXml = R"(<node>
  <interface name="org.freedesktop.GeoClue2.Location">
    <property name="Latitude" type="d" access="read"/>
    <property name="Longitude" type="d" access="read"/>
    <property name="Accuracy" type="d" access="read"/>
  </interface>
</node>)";

    [[nodiscard]] int count(const std::string& method) const {
        const auto calls = client_.calls();
        return static_cast<int>(std::ranges::count_if(
            calls, [&](const std::string& call) { return call.starts_with(method + " "); }));
    }

    fakes::FakeObject manager_;
    fakes::FakeObject client_;
    fakes::FakeObject location_;
    bool owned_ = false;
    platform::dbus::NameOwner owner_;
};

} // namespace lunebar::testing
