#include "lunebar/core/files.hpp"
#include "lunebar/services/system/disks.hpp"
#include "lunebar/services/system/proc.hpp"
#include "lunebar/services/system/processes.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
#include <unistd.h>

using namespace lunebar::services::system;
using namespace std::string_view_literals;

TEST_CASE("times count iowait as idle", "[services][system]") {
    const auto stat = parse_stat("cpu  100 0 50 800 50 0 0 0 0 0\ncpu0 100 0 50 800 50 0 0 0 0 0\n"
                                 "btime 1\n");
    REQUIRE(stat);
    CHECK(stat->total == Times{.total = 1000, .idle = 850});
    CHECK(stat->cores.size() == 1);
}

TEST_CASE("an old kernel's four columns are enough", "[services][system]") {
    const auto stat = parse_stat("cpu 10 0 10 80\ncpu0 10 0 10 80\n");
    REQUIRE(stat);
    CHECK(stat->total == Times{.total = 100, .idle = 80});
}

TEST_CASE("a stat with no cpu line, or a broken one, has no times", "[services][system]") {
    CHECK_FALSE(parse_stat("btime 1\n"));
    CHECK_FALSE(parse_stat("cpu a b c d\n"));
    CHECK_FALSE(parse_stat(""));
}

TEST_CASE("usage is the busy share between readings", "[services][system]") {
    const Times before{.total = 1000, .idle = 850};
    CHECK(usage(before, {.total = 1100, .idle = 875}) == 75.0);
    CHECK_FALSE(usage(before, before));                         // no time passed
    CHECK_FALSE(usage(before, {.total = 10, .idle = 5}));       // went back
    CHECK(usage(before, {.total = 1100, .idle = 1200}) == 0.0); // idle cannot exceed the total
}

namespace {

constexpr auto kMeminfo = "MemTotal: 32000000 kB\nMemFree: 1000000 kB\nMemAvailable: 20000000 kB\n"
                          "Buffers: 100000 kB\nCached: 6000000 kB\nSwapCached: 0 kB\n"
                          "SwapTotal: 8000000 kB\nSwapFree: 7600000 kB\nDirty: 0 kB\n"sv;

} // namespace

TEST_CASE("memory is in bytes with cache and buffers", "[services][system]") {
    const auto memory = parse_meminfo(kMeminfo);
    REQUIRE(memory);
    CHECK(memory->total == 32'000'000ULL * 1024);
    CHECK(memory->available == 20'000'000ULL * 1024);
    CHECK(memory->cached == 6'100'000ULL * 1024);
    CHECK(memory->swap_total == 8'000'000ULL * 1024);
    CHECK(memory->swap_free == 7'600'000ULL * 1024);
}

TEST_CASE("memory needs MemAvailable", "[services][system]") {
    std::string old(kMeminfo);
    const auto at = old.find("MemAvailable: 20000000 kB\n");
    old.erase(at, std::string_view("MemAvailable: 20000000 kB\n").size());
    CHECK_FALSE(parse_meminfo(old));
    CHECK_FALSE(parse_meminfo(""));
}

TEST_CASE("load averages, uptime and the cpu model", "[services][system]") {
    CHECK(parse_loadavg("1.5 1.25 1.0 2/1234 5678\n") == std::array<double, 3>{1.5, 1.25, 1.0});
    CHECK_FALSE(parse_loadavg("1.5 x 1.0\n"));
    CHECK_FALSE(parse_loadavg("1.5\n"));
    CHECK(parse_uptime("350735.47 234388.90\n") == 350735.47);
    CHECK_FALSE(parse_uptime(""));
    CHECK(parse_model("processor\t: 0\nmodel name\t: AMD  Ryzen 7   3700X\nmodel name : x\n") ==
          "AMD Ryzen 7 3700X");
    CHECK_FALSE(parse_model("processor : 0\nCPU part : 0xd08\n"));
}

TEST_CASE("online cores from ranges", "[services][system]") {
    CHECK(online("0-3,6\n") == std::vector<std::uint32_t>{0, 1, 2, 3, 6});
    CHECK(online("0\n") == std::vector<std::uint32_t>{0});
    CHECK(online("").empty());
    CHECK(online("a-b").empty());
}

namespace {

constexpr auto kMounts = "proc /proc proc rw,nosuid 0 0\n"
                         "/dev/nvme0n1p3 / btrfs rw,subvol=/root 0 0\n"
                         "tmpfs /tmp tmpfs rw 0 0\n"
                         "/dev/nvme0n1p3 /home btrfs rw,subvol=/home 0 0\n"
                         "/dev/nvme0n1p1 /boot/efi vfat rw 0 0\n"
                         "/dev/loop0 /var/lib/snapd/snap/core squashfs ro 0 0\n"
                         "/dev/mapper/luks-1234 /mnt/My\\040Disk ext4 rw 0 0\n"
                         "tank/data /tank zfs rw 0 0\n"sv;

} // namespace

TEST_CASE("block devices once each at their shortest mount", "[services][system]") {
    // No proc, tmpfs, loop, zfs dataset or second btrfs subvolume.
    const std::vector<Mount> expected{
        {.device = "/dev/nvme0n1p3", .mount = "/", .fs = "btrfs"},
        {.device = "/dev/nvme0n1p1", .mount = "/boot/efi", .fs = "vfat"},
        {.device = "/dev/mapper/luks-1234", .mount = "/mnt/My Disk", .fs = "ext4"},
    };
    CHECK(mounts(kMounts) == expected);
}

TEST_CASE("escapes are decoded and a stray backslash is kept", "[services][system]") {
    CHECK(unescape("/a\\040b\\011c") == "/a b\tc");
    CHECK(unescape("/a\\b") == "/a\\b");
    CHECK(unescape("/a\\9") == "/a\\9");
}

TEST_CASE("the root has sizes, and a mount that is gone has none", "[services][system]") {
    const Mount root{.device = "/dev/root", .mount = "/", .fs = "any"};
    const auto disk = sizes(root);
    REQUIRE(disk);
    CHECK(disk->total > 0);
    CHECK(disk->used <= disk->total);
    CHECK(disk->available <= disk->total);
    CHECK_FALSE(sizes({.device = "x", .mount = "/no/such/mount", .fs = "any"}));
}

TEST_CASE("a process stat's name may hold spaces and parentheses", "[services][system]") {
    const auto sample = parse_process_stat(
        "42 (Web Content (x)) S 1 42 42 0 -1 4194304 100 0 0 0 7 3 0 0 20 0 1 0 100 1000 25 "
        "18446744073709551615\n");
    REQUIRE(sample);
    CHECK(sample->name == "Web Content (x)");
    CHECK(sample->ticks == 10);
    CHECK(sample->pages == 25);
    CHECK_FALSE(parse_process_stat("42 (short) S 1\n"));
    CHECK_FALSE(parse_process_stat("garbage"));
}

namespace {

Sample sample(std::string name, std::uint64_t ticks, std::uint64_t pages) {
    return {.name = std::move(name), .ticks = ticks, .pages = pages};
}

} // namespace

TEST_CASE("the busiest by cpu over the tick", "[services][system]") {
    const Scan before{{1, sample("a", 100, 10)}, {2, sample("b", 100, 10)}};
    const Scan after{
        {1, sample("a", 150, 10)}, {2, sample("b", 300, 10)}, {3, sample("new", 40, 99)}};
    const auto found = busiest(before, after, 2.0, 100, 4096);
    REQUIRE(found.size() == 3);
    CHECK(found[0].name == "b");
    CHECK(found[0].cpu == 100.0);
    CHECK(found[1].cpu == 25.0);
    CHECK(found[2].name == "new"); // new counts from now
    CHECK(found[2].cpu == 0.0);
    CHECK(found[2].memory == std::uint64_t{99} * 4096);
}

TEST_CASE("a reused pid starts over and the list is short", "[services][system]") {
    const Scan before{{7, sample("old", 0, 0)}};
    const Scan after{{7, sample("other", 500, 0)}};
    CHECK(busiest(before, after, 1.0, 100, 4096)[0].cpu == 0.0);
    Scan many;
    for (std::uint32_t pid = 0; pid < 20; ++pid) {
        many.emplace(pid, sample("p", pid, 0));
    }
    CHECK(busiest({}, many, 1.0, 100, 4096).size() == kListed);
}

TEST_CASE("this process is found", "[services][system]") {
    const auto found = scan("/proc");
    REQUIRE(found.contains(static_cast<std::uint32_t>(::getpid())));
}

TEST_CASE("the real files can be read", "[services][system]") {
    CHECK(parse_stat(lunebar::core::read_text_file("/proc/stat").value_or("")));
    CHECK(parse_meminfo(lunebar::core::read_text_file("/proc/meminfo").value_or("")));
    CHECK(parse_loadavg(lunebar::core::read_text_file("/proc/loadavg").value_or("")));
    CHECK(parse_uptime(lunebar::core::read_text_file("/proc/uptime").value_or("")));
}

TEST_CASE("any whitespace separates the columns", "[services][system]") {
    CHECK(parse_uptime("350735.47\n") == 350735.47);
    CHECK(parse_uptime("  12.5\t3.0\r\n") == 12.5);
    CHECK(parse_loadavg("1.5\t1.25  1.0\n") == std::array<double, 3>{1.5, 1.25, 1.0});
    CHECK(parse_model("model name\t:\tAMD\tRyzen\n") == "AMD Ryzen");
}

TEST_CASE("a cpu line needs its four required columns", "[services][system]") {
    CHECK_FALSE(parse_stat("cpu\n"));
    CHECK_FALSE(parse_stat("cpu 10 20\n"));
    CHECK_FALSE(parse_stat("cpu 10 20 30\n"));
    CHECK(parse_stat("cpu 10 20 30 40\n"));
}

TEST_CASE("an online list may have spaces and end at the largest number", "[services][system]") {
    CHECK(online("0-3, 6\n") == std::vector<std::uint32_t>{0, 1, 2, 3, 6});
    CHECK(online(" 2 \n") == std::vector<std::uint32_t>{2});
    CHECK(online("4294967295") == std::vector<std::uint32_t>{4294967295U});
    CHECK(online("4294967294-4294967295") == std::vector<std::uint32_t>{4294967294U, 4294967295U});
}
