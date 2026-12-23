#pragma once

#include "lunebar/core/files.hpp"

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lunebar::testing {

/// A `core::FileWatcher` whose changes a test reports by hand.
class FakeFileWatcher final : public core::FileWatcher {
public:
    [[nodiscard]] std::unique_ptr<core::FileWatch>
    watch(std::string path, std::move_only_function<void()> on_change) override {
        auto entry = std::make_shared<Entry>(std::move(path), std::move(on_change));
        entries_.push_back(entry);
        return std::make_unique<Watch>(*this, std::move(entry));
    }

    /// The paths being watched now.
    [[nodiscard]] std::vector<std::string> watched() const {
        std::vector<std::string> paths;
        for (const auto& entry : entries_) {
            paths.push_back(entry->path);
        }
        return paths;
    }

    /// Reports a change to every watch on `path`. A callback may free any watch, its own or
    /// another: one freed before its turn is skipped.
    void changed(const std::string& path) {
        const auto snapshot = entries_;
        for (const auto& entry : snapshot) {
            if (entry->alive && entry->path == path) {
                entry->on_change();
            }
        }
    }

private:
    /// What a watch reports through; shared so a change being delivered outlives a freed watch.
    struct Entry {
        Entry(std::string watched, std::move_only_function<void()> report)
            : path(std::move(watched)), on_change(std::move(report)) {}

        std::string path;
        std::move_only_function<void()> on_change;
        bool alive = true;
    };

    struct Watch final : core::FileWatch {
        Watch(FakeFileWatcher& watcher, std::shared_ptr<Entry> watched)
            : owner(watcher), entry(std::move(watched)) {}
        ~Watch() override {
            entry->alive = false;
            std::erase(owner.entries_, entry);
        }

        FakeFileWatcher& owner;
        std::shared_ptr<Entry> entry;
    };

    std::vector<std::shared_ptr<Entry>> entries_;
};

} // namespace lunebar::testing
