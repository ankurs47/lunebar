#include "lunebar/services/audio/convert.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::services::audio;
namespace pulse = lunebar::platform::pulse;

namespace {

constexpr auto kNormal = pulse::kNormalVolume;

pulse::Port port(pulse::Availability available) {
    return {
        .name = "p", .description = "", .available = available, .type = pulse::PortType::Unknown};
}

} // namespace

TEST_CASE("a device is plugged by its best port", "[services][audio]") {
    using pulse::Availability;
    CHECK(plugged_by({}) == Plugged::Yes); // no ports: network or virtual
    const std::vector no_yes_unknown = {port(Availability::No), port(Availability::Yes),
                                        port(Availability::Unknown)};
    CHECK(plugged_by(no_yes_unknown) == Plugged::Yes);
    const std::vector no_unknown = {port(Availability::No), port(Availability::Unknown)};
    CHECK(plugged_by(no_unknown) == Plugged::Unknown);
    const std::vector none = {port(Availability::No), port(Availability::No)};
    CHECK(plugged_by(none) == Plugged::No);
}

TEST_CASE("a port kind is its type, and unknown is none", "[services][audio]") {
    CHECK(kind_name(pulse::PortType::Headphones) == "headphones");
    CHECK(kind_name(pulse::PortType::Hdmi) == "hdmi");
    CHECK(kind_name(pulse::PortType::HiFi) == "hifi");
    CHECK_FALSE(kind_name(pulse::PortType::Unknown));
}

TEST_CASE("a level is the loudest channel, and scaling keeps the balance", "[services][audio]") {
    CHECK_FALSE(percent_of({}));
    CHECK_FALSE(percent_of({pulse::kMaxVolume + 1}));
    const pulse::Volumes stereo = {kNormal / 2, kNormal};
    CHECK(percent_of(stereo) == 100.0);
    const auto half = scaled(stereo, 50.0);
    CHECK(percent_of(half) == 50.0);
    CHECK(half[0] < half[1]); // left stays quieter
    CHECK(half[0] == kNormal / 4);
    CHECK(percent_of(scaled({0, 0}, 30.0)) == 30.0); // silence has no balance to keep
    CHECK(percent_of(scaled(stereo, 1e9)) == percent_of({pulse::kMaxVolume}));
}

TEST_CASE("a device record becomes a device with its properties", "[services][audio]") {
    pulse::Device record;
    record.index = 3;
    record.name = "alsa_output.pci";
    record.description = "Built-in Audio";
    record.props = {
        {"node.nick", "Speakers"}, {"device.icon_name", "audio-card"}, {"device.form_factor", ""}};
    record.volume = {kNormal, kNormal / 2};
    record.mute = true;
    record.ports = {{.name = "hp",
                     .description = "Headphones",
                     .available = pulse::Availability::No,
                     .type = pulse::PortType::Headphones}};
    record.active_port = "hp";
    const auto converted = convert(record);
    CHECK(converted.item.id == "alsa_output.pci");
    CHECK(converted.item.name == "Built-in Audio");
    CHECK(converted.item.short_name == "Speakers");
    CHECK(converted.item.icon == "audio-card");
    CHECK_FALSE(converted.item.form_factor); // empty says nothing
    CHECK(converted.item.volume == 100.0);
    CHECK(converted.item.muted);
    REQUIRE(converted.item.ports.size() == 1);
    CHECK(converted.item.ports[0] == Port{"hp", "Headphones", false, "headphones"});
    CHECK(converted.item.port == "hp");
    CHECK(converted.item.plugged == Plugged::No);
    CHECK(converted.volumes == record.volume);
}

TEST_CASE("a device with no description is named by its id", "[services][audio]") {
    pulse::Device record;
    record.name = "bare";
    const auto converted = convert(record);
    CHECK(converted.item.name == "bare");
    CHECK(converted.item.short_name == "bare");
    CHECK_FALSE(converted.item.volume); // no channels: unknown
}

TEST_CASE("a stream record names its app, its title and its icon source", "[services][audio]") {
    pulse::Stream record;
    record.index = 12;
    record.name = "playback";
    record.props = {{"application.name", "Player"},
                    {"application.process.binary", "player-bin"},
                    {"application.icon_name", ""},
                    {"media.name", "Song"}};
    record.volume = {kNormal / 5};
    const auto converted = convert(record);
    CHECK(converted.item.id == 12);
    CHECK(converted.item.app == "Player");
    CHECK(converted.item.app_id == "player-bin"); // the empty icon name is skipped
    CHECK(converted.item.title == "Song");
    CHECK(converted.item.volume == 20.0);

    record.props.erase("media.name");
    record.props["pipewire.access.portal.app_id"] = "org.example.Player";
    const auto portal = convert(record);
    CHECK(portal.item.title == "playback");
    CHECK(portal.item.app_id == "org.example.Player");
}
