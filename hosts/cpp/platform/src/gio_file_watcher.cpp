#include "lunebar/platform/gio_file_watcher.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/platform/gio_call.hpp"

#include <giomm/file.h>
#include <giomm/filemonitor.h>
#include <sigc++/connection.h>

#include <memory>

namespace lunebar::platform {

namespace {

class GioFileWatch final : public core::FileWatch {
public:
    GioFileWatch(core::Scheduler& scheduler, const std::string& path,
                 std::move_only_function<void()> on_change)
        : scheduler_(scheduler),
          on_change_(std::make_shared<std::move_only_function<void()>>(std::move(on_change))) {
        try {
            monitor_ =
                Gio::File::create_for_path(path)->monitor_file(Gio::FileMonitorFlags::WATCH_MOVES);
        } catch (const Glib::Error& error) {
            throw error_from_glib(error);
        }
        saw_ = monitor_->signal_changed().connect(
            [this](const Glib::RefPtr<Gio::File>&, const Glib::RefPtr<Gio::File>&,
                   Gio::FileMonitor::Event event) { saw(event); });
    }

    ~GioFileWatch() override {
        saw_.disconnect();
        settle_.reset();
        if (monitor_) {
            monitor_->cancel();
        }
    }

    GioFileWatch(const GioFileWatch&) = delete;
    GioFileWatch& operator=(const GioFileWatch&) = delete;
    GioFileWatch(GioFileWatch&&) = delete;
    GioFileWatch& operator=(GioFileWatch&&) = delete;

private:
    // An event: (re)starts the settle timer.
    void saw(Gio::FileMonitor::Event event) {
        if (event == Gio::FileMonitor::Event::ATTRIBUTE_CHANGED) {
            return;
        }
        settle_ = core::ScopedTimer(scheduler_, scheduler_.after(GioFileWatcher::kSettle, [this] {
            settle_ = {};
            // The handler can free this watch (a reload re-creating it): the callback it runs
            // from must outlive the watch.
            const auto running = on_change_;
            (*running)();
        }));
    }

    core::Scheduler& scheduler_;
    std::shared_ptr<std::move_only_function<void()>> on_change_;
    Glib::RefPtr<Gio::FileMonitor> monitor_;
    sigc::connection saw_;
    core::ScopedTimer settle_;
};

} // namespace

std::unique_ptr<core::FileWatch> GioFileWatcher::watch(std::string path,
                                                       std::move_only_function<void()> on_change) {
    return std::make_unique<GioFileWatch>(scheduler_, path, std::move(on_change));
}

} // namespace lunebar::platform
