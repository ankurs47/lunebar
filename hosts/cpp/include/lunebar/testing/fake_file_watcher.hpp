#pragma once

#include "lunebar/core/files.hpp"

#include <string>
#include <vector>

namespace lunebar::testing {

/// A `core::FileWatcher` whose changes a test reports by hand.
class FakeFileWatcher final : public core::FileWatcher {
public:
    [[nodiscard]] std::unique_ptr<core::FileWatch>
    watch(std::string path, std::move_only_function<void()> on_change) override {
        auto watch = std::make_unique<Watch>(*this, std::move(path), std::move(on_change));
        watches_.push_back(watch.get());
        return watch;
    }

    /// The paths being watched now.
    [[nodiscard]] std::vector<std::string> watched() const {
        std::vector<std::string> paths;
        for (const auto* watch : watches_) {
            paths.push_back(watch->path);
        }
        return paths;
    }

    /// Reports a change to every watch on `path`.
    void changed(const std::string& path) {
        const auto snapshot = watches_;
        for (auto* watch : snapshot) {
            if (watch->path == path) {
                watch->on_change();
            }
        }
    }

private:
    struct Watch final : core::FileWatch {
        Watch(FakeFileWatcher& watcher, std::string watched, std::move_only_function<void()> report)
            : owner(watcher), path(std::move(watched)), on_change(std::move(report)) {}
        ~Watch() override { std::erase(owner.watches_, this); }

        FakeFileWatcher& owner;
        std::string path;
        std::move_only_function<void()> on_change;
    };

    std::vector<Watch*> watches_;
};

} // namespace lunebar::testing
