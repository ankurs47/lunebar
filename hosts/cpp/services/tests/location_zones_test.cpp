#include "lunebar/services/location/time_zone.hpp"
#include "lunebar/services/location/zones.hpp"
#include "lunebar/testing/temp_dir.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <map>

using namespace lunebar;
using namespace lunebar::services::location;
using Catch::Approx;

namespace {

constexpr auto kTable = "# tz zone descriptions\n"
                        "#codes\tcoordinates\tTZ\tcomments\n"
                        "DE,DK,NO,SE,SJ\t+5230+01322\tEurope/Berlin\tmost of Germany\n"
                        "CL\t-3327-07040\tAmerica/Santiago\tmost of Chile\n"
                        "IN\t+2232+08822\tAsia/Kolkata\n"
                        "US\t+404251-0740023\tAmerica/New_York\tEastern (most areas)\n";

bool near(const std::optional<Coordinates>& found, double latitude, double longitude) {
    return found && found->latitude == Approx(latitude).margin(1e-3) &&
           found->longitude == Approx(longitude).margin(1e-3);
}

core::Environment environment(std::map<std::string, std::string> variables) {
    return [variables = std::move(variables)](std::string_view name) -> std::optional<std::string> {
        const auto found = variables.find(std::string(name));
        return found != variables.end() ? std::optional(found->second) : std::nullopt;
    };
}

} // namespace

TEST_CASE("a zone has its city in degrees with signs and seconds", "[services][location]") {
    CHECK(near(coordinates(kTable, "Europe/Berlin"), 52.5, 13.366'667));
    CHECK(near(coordinates(kTable, "America/Santiago"), -33.45, -70.666'667));
    CHECK(near(coordinates(kTable, "America/New_York"), 40.714'167, -74.006'389));
    CHECK_FALSE(coordinates(kTable, "Asia/Calcutta"));
    CHECK_FALSE(coordinates(kTable, "UTC"));
}

TEST_CASE("malformed positions are nothing", "[services][location]") {
    for (const auto* const position :
         {"", "+", "5230+01322", "+5230", "+52x0+01322", "+5230+0132", "+523+01322"}) {
        INFO(position);
        CHECK_FALSE(iso6709(position));
    }
}

TEST_CASE("links name their target", "[services][location]") {
    constexpr auto zi = "# version 2025b\nZ Asia/Kolkata 5:53:28 - LMT 1854 Jun 28\n"
                        "L Asia/Kolkata Asia/Calcutta\nL Etc/UTC UTC\n";
    CHECK(link_target(zi, "Asia/Calcutta") == "Asia/Kolkata");
    CHECK(link_target(zi, "UTC") == "Etc/UTC");
    CHECK_FALSE(link_target(zi, "Asia/Kolkata"));
}

TEST_CASE("TZ names the zone in any of its forms", "[services][location]") {
    for (const auto* const tz :
         {"Europe/Berlin", ":Europe/Berlin", "/usr/share/zoneinfo/Europe/Berlin"}) {
        INFO(tz);
        CHECK(local_zone(environment({{"TZ", tz}}), "/nonexistent") == "Europe/Berlin");
    }
}

TEST_CASE("without TZ the link at localtime names the zone", "[services][location]") {
    const testing::TempDir dir;
    CHECK_FALSE(local_zone(environment({}), dir.path() / "localtime"));
    std::filesystem::create_symlink("../usr/share/zoneinfo/Asia/Tokyo", dir.path() / "localtime");
    CHECK(local_zone(environment({}), dir.path() / "localtime") == "Asia/Tokyo");
    CHECK(local_zone(environment({{"TZ", ""}}), dir.path() / "localtime") == "Asia/Tokyo");
}

TEST_CASE("TZDIR moves tzdata", "[services][location]") {
    CHECK(tzdata_dir(environment({{"TZDIR", "/nix/zoneinfo"}})) == "/nix/zoneinfo");
    CHECK(tzdata_dir(environment({})) == "/usr/share/zoneinfo");
}

TEST_CASE("a link is located at its target and missing tzdata is nothing", "[services][location]") {
    const testing::TempDir dir;
    CHECK_FALSE(city_of(dir.path(), "Europe/Berlin"));
    dir.write("zone1970.tab", "IN\t+2232+08822\tAsia/Kolkata\n");
    CHECK_FALSE(city_of(dir.path(), "Asia/Calcutta")); // no tzdata.zi
    dir.write("tzdata.zi", "L Asia/Kolkata Asia/Calcutta\n");
    CHECK(near(city_of(dir.path(), "Asia/Calcutta"), 22.533'333, 88.366'667));
    CHECK(near(city_of(dir.path(), "Asia/Kolkata"), 22.533'333, 88.366'667));
}
