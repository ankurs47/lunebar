#include "lunebar/services/brightness/snapshot.hpp"

#include <algorithm>

namespace lunebar::services::brightness {

Write FakeBackend::set_level(const std::string& id, std::uint32_t level) {
    record({id, level});
    update([&](Snapshot& snapshot) {
        for (auto& display : snapshot.displays) {
            if (display.id == id) {
                display.level = level;
            }
        }
    });
    return nothing_sent();
}

void FakeBackend::use_ddc(bool on) {
    record({"ddc", on ? 1U : 0U});
}

} // namespace lunebar::services::brightness
