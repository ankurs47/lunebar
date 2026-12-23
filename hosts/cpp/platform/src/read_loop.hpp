#pragma once

#include <giomm/cancellable.h>
#include <giomm/inputstream.h>
#include <glibmm/bytes.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::platform {

/// Reads a GIO input stream in chunks until its end. Cancelling `cancellable` stops it, and
/// nothing is reported after that: whoever cancels is gone.
class ReadLoop : public std::enable_shared_from_this<ReadLoop> {
public:
    using OnChunk = std::move_only_function<void(std::string_view)>;
    /// The end of the input (no error) or a read error's message; once.
    using OnDone = std::move_only_function<void(std::optional<std::string>)>;

    static void start(Glib::RefPtr<Gio::InputStream> input,
                      Glib::RefPtr<Gio::Cancellable> cancellable, OnChunk on_chunk,
                      OnDone on_done) {
        auto loop = std::shared_ptr<ReadLoop>(new ReadLoop(
            std::move(input), std::move(cancellable), std::move(on_chunk), std::move(on_done)));
        loop->next();
    }

private:
    static constexpr gsize kChunk = gsize{64} * 1024;

    ReadLoop(Glib::RefPtr<Gio::InputStream> input, Glib::RefPtr<Gio::Cancellable> cancellable,
             OnChunk on_chunk, OnDone on_done)
        : input_(std::move(input)), cancellable_(std::move(cancellable)),
          on_chunk_(std::move(on_chunk)), on_done_(std::move(on_done)) {}

    void next() {
        input_->read_bytes_async(
            kChunk,
            [self = shared_from_this()](Glib::RefPtr<Gio::AsyncResult>& result) {
                self->read(result);
            },
            cancellable_);
    }

    void read(Glib::RefPtr<Gio::AsyncResult>& result) {
        if (cancellable_->is_cancelled()) {
            return;
        }
        try {
            const auto bytes = input_->read_bytes_finish(result);
            gsize size = 0;
            const auto* data = static_cast<const char*>(bytes->get_data(size));
            if (size == 0) {
                return on_done_(std::nullopt);
            }
            on_chunk_(std::string_view(data, size));
        } catch (const Glib::Error& error) {
            return on_done_(std::string(error.what()));
        }
        if (!cancellable_->is_cancelled()) {
            next();
        }
    }

    Glib::RefPtr<Gio::InputStream> input_;
    Glib::RefPtr<Gio::Cancellable> cancellable_;
    OnChunk on_chunk_;
    OnDone on_done_;
};

} // namespace lunebar::platform
