#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/value.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/ui/weak_ref.hpp"

#include <gtkmm/picture.h>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>

namespace lunebar::bridge {

/// A picture's `file`, decoded on the pool: cover art takes tens of milliseconds to decode, which
/// would hold up a frame on every track change. The main thread gets the pixels and wraps them in
/// a texture. A picture keeps what it shows until the new image is ready, and is emptied when the
/// file cannot be loaded; of two loads for one picture, only the newer is shown.
class PictureLoader {
public:
    explicit PictureLoader(Bridge& bridge) noexcept : bridge_(bridge) {}

    /// Starts showing `value` (a path, a URI, or null for none) in `picture`, which is the widget
    /// under handle `id`. Throws `HostError::invalid` for any other value.
    void set_file(std::uint32_t id, Gtk::Picture& picture, const contract::Value& value);

private:
    /// A picture may be gone by the time its image is ready.
    core::Task<void> load(std::uint32_t id, std::uint64_t token, std::string source,
                          std::shared_ptr<ui::WeakRef<Gtk::Picture>> picture);

    Bridge& bridge_;
    /// The newest load asked of each picture, by handle; an older one that finishes later is
    /// dropped.
    std::unordered_map<std::uint32_t, std::uint64_t> latest_;
    std::uint64_t counter_ = 0;
    /// After the rest: destroying it stops the loads, which use them.
    core::TaskScope scope_;
};

} // namespace lunebar::bridge
