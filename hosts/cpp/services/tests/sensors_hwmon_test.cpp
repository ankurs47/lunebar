#include "lunebar/services/sensors/hwmon.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <unistd.h>
#include <vector>

using namespace lunebar::services::sensors;
namespace fs = std::filesystem;

namespace {

/// A sysfs class folder: hwmon chips as folders of one-value files, a chip's `device` a link to a
/// folder named as its device.
class Tree {
public:
    Tree() {
        auto pattern = (fs::temp_directory_path() / "lunebar-hwmon-XXXXXX").string();
        REQUIRE(mkdtemp(pattern.data()) != nullptr);
        dir_ = pattern;
        fs::create_directory(root());
        fs::create_directory(dir_ / "devices");
    }
    ~Tree() {
        std::error_code ignored;
        fs::remove_all(dir_, ignored);
    }
    Tree(const Tree&) = delete;
    Tree& operator=(const Tree&) = delete;

    [[nodiscard]] fs::path root() const { return dir_ / "class"; }

    void dir(const std::string& name) const { fs::create_directory(root() / name); }

    void files(const std::string& folder,
               const std::vector<std::pair<std::string, std::string>>& files) const {
        for (const auto& [file, text] : files) {
            std::ofstream(root() / folder / file) << text << '\n';
        }
    }

    void chip(const std::string& folder, const std::string& name,
              const std::optional<std::string>& device,
              const std::vector<std::pair<std::string, std::string>>& inputs) const {
        dir(folder);
        files(folder, {{"name", name}});
        files(folder, inputs);
        if (device) {
            const auto target = dir_ / "devices" / *device;
            fs::create_directories(target);
            fs::create_directory_symlink(target, root() / folder / "device");
        }
    }

private:
    fs::path dir_;
};

std::vector<std::string> ids_of(const std::vector<Reading>& readings) {
    std::vector<std::string> ids;
    ids.reserve(readings.size());
    for (const auto& reading : readings) {
        ids.push_back(reading.id);
    }
    return ids;
}

using Ids = std::vector<std::string>;

} // namespace

TEST_CASE("readings come in our units with labels and limits", "[services][sensors]") {
    const Tree tree;
    tree.chip("hwmon1", "amdgpu", "0000:0a:00.0",
              {{"temp1_input", "38000"},
               {"temp1_label", "edge"},
               {"temp1_crit", "100000"},
               {"temp1_crit_hyst", "-273150"},
               {"fan1_input", "0"},
               {"fan1_max", "3000"},
               {"in0_input", "661"},
               {"in0_label", "vddgfx"},
               {"power1_average", "13000000"},
               {"power1_cap", "170000000"},
               {"power1_label", "PPT"}});
    const auto found = read_hwmon(tree.root());
    REQUIRE(found.size() == 4);
    CHECK(ids_of(found) == Ids{"amdgpu/temp1", "amdgpu/fan1", "amdgpu/in0", "amdgpu/power1"});
    CHECK(found[0].label == "edge");
    CHECK(found[0].value == 38.0);
    CHECK(found[0].critical == 100.0);
    CHECK_FALSE(found[0].high);
    CHECK(found[1].kind == Kind::Fan);
    CHECK(found[1].high == 3000.0);
    CHECK(found[1].label == "fan1");
    CHECK(found[2].value == 0.661);
    CHECK(found[3].kind == Kind::Power);
    CHECK(found[3].value == 13.0);
    CHECK(found[3].high == 170.0);
}

TEST_CASE("an unreadable input or chip is skipped alone", "[services][sensors]") {
    const Tree tree;
    tree.chip("hwmon3", "asusec", std::nullopt,
              {{"temp1_input", "44000"},
               {"temp1_label", "Chipset"},
               {"temp2_input", "35000"},
               {"temp2_label", "CPU"},
               {"temp4_label", "T_Sensor"},
               {"temp4_input", ""},
               {"curr1_input", "1000"},
               {"curr1_label", "CPU"}});
    tree.chip("hwmon4", "asus", std::nullopt, {});
    tree.dir("hwmon9");
    // No T_Sensor, no empty chip, no chip without a name; two `CPU` labels, two ids.
    CHECK(ids_of(read_hwmon(tree.root())) == Ids{"asusec/temp1", "asusec/temp2", "asusec/curr1"});
}

TEST_CASE("chips sharing a name are told apart by device", "[services][sensors]") {
    const Tree tree;
    tree.chip("hwmon0", "nvme", "nvme0", {{"temp1_input", "39000"}, {"temp1_max", "65261850"}});
    tree.chip("hwmon7", "nvme", "nvme1", {{"temp1_input", "41000"}});
    tree.chip("hwmon2", "k10temp", "0000:00:18.3", {{"temp1_input", "35000"}});
    const auto found = read_hwmon(tree.root());
    CHECK(ids_of(found) == Ids{"k10temp/temp1", "nvme@nvme0/temp1", "nvme@nvme1/temp1"});
    CHECK_FALSE(found[1].high); // an NVMe drive's 65535 K is no limit
}

TEST_CASE("chips sharing a name and no device are told apart by folder", "[services][sensors]") {
    const Tree tree;
    tree.chip("hwmon3", "acpitz", std::nullopt, {{"temp1_input", "30000"}});
    tree.chip("hwmon5", "acpitz", std::nullopt, {{"temp1_input", "31000"}});
    CHECK(ids_of(read_hwmon(tree.root())) == Ids{"acpitz@hwmon3/temp1", "acpitz@hwmon5/temp1"});
}

TEST_CASE("inputs count in number order", "[services][sensors]") {
    const Tree tree;
    tree.chip("hwmon0", "nct6798", std::nullopt,
              {{"temp10_input", "1000"}, {"temp9_input", "2000"}});
    CHECK(ids_of(read_hwmon(tree.root())) == Ids{"nct6798/temp9", "nct6798/temp10"});
}

TEST_CASE("no root is no readings", "[services][sensors]") {
    CHECK(read_hwmon("/no/such/dir").empty());
}

TEST_CASE("this machine's ids are unique", "[services][sensors]") {
    const auto found = read_hwmon("/sys/class/hwmon");
    std::set<std::string> ids;
    for (const auto& reading : found) {
        ids.insert(reading.id);
    }
    CHECK(ids.size() == found.size());
}
