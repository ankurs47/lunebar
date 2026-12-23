#include "picture_loader.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"

#include <gdkmm/memorytexture.h>
#include <gdkmm/texture.h>
#include <gdkmm/texturedownloader.h>
#include <giomm/file.h>
#include <glibmm/bytes.h>
#include <gtkmm/picture.h>

#include <memory>
#include <optional>
#include <utility>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;

namespace {

/// A decoded image, as premultiplied RGBA: what a `Gdk::MemoryTexture` is made from. The bytes
/// are shared between threads, not copied, into the texture.
struct Pixels {
    int width;
    int height;
    gsize stride;
    Glib::RefPtr<Glib::Bytes> data;
};

// Runs on a pool thread: GDK textures decode without a display.
Pixels decode(const std::string& source) {
    try {
        const auto file = Gio::File::create_for_commandline_arg(source);
        const auto texture = Gdk::Texture::create_from_file(file);
        Gdk::TextureDownloader downloader(texture);
        downloader.set_format(Gdk::MemoryFormat::R8G8B8A8_PREMULTIPLIED);
        gsize stride = 0;
        auto data = downloader.download_bytes(stride);
        return {texture->get_width(), texture->get_height(), stride, std::move(data)};
    } catch (const Glib::Error& error) {
        throw core::Error::failed(error.what());
    }
}

Glib::RefPtr<Gdk::Texture> texture_of(const Pixels& pixels) {
    return Gdk::MemoryTexture::create(pixels.width, pixels.height,
                                      Gdk::MemoryTexture::Format::R8G8B8A8_PREMULTIPLIED,
                                      pixels.data, pixels.stride);
}

} // namespace

class PictureLoader::WeakPicture {
public:
    // gtkmm has no weak reference, so this is the GLib one.
    explicit WeakPicture(Gtk::Picture& picture) { g_weak_ref_init(&ref_, picture.gobj()); }
    ~WeakPicture() { g_weak_ref_clear(&ref_); }
    WeakPicture(const WeakPicture&) = delete;
    WeakPicture& operator=(const WeakPicture&) = delete;

    /// The picture, held for the caller, or null once it is gone.
    [[nodiscard]] Glib::RefPtr<Gtk::Picture> get() {
        auto* const held = static_cast<GtkPicture*>(g_weak_ref_get(&ref_));
        return held != nullptr ? Glib::make_refptr_for_instance(Glib::wrap(held)) : nullptr;
    }

private:
    GWeakRef ref_;
};

void PictureLoader::set_file(std::uint32_t id, Gtk::Picture& picture, const Value& value) {
    if (!value.is_null() && !value.as_str()) {
        throw HostError::invalid("GtkPicture.file: expected a path or URI");
    }
    const auto token = ++counter_;
    const auto source = value.as_str();
    if (!source) {
        latest_.erase(id);
        picture.set_paintable({});
        return;
    }
    // As PropertyBinder does for a file path: GLib would read to the first NUL.
    if (source->contains('\0')) {
        throw HostError::invalid("GtkPicture.file can't hold a NUL character");
    }
    latest_[id] = token;
    scope_.spawn(load(id, token, std::string(*source), std::make_shared<WeakPicture>(picture)));
}

core::Task<void> PictureLoader::load(std::uint32_t id, std::uint64_t token, std::string source,
                                     std::shared_ptr<WeakPicture> picture) {
    std::optional<Pixels> pixels;
    std::string failure;
    try {
        pixels = co_await bridge_.pool().run(bridge_.scheduler(), scope_.stop_token(),
                                             [source] { return decode(source); });
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            co_return;
        }
        failure = error.what();
    }
    const auto newest = latest_.find(id);
    if (newest == latest_.end() || newest->second != token) {
        co_return;
    }
    latest_.erase(newest);
    const auto target = picture->get();
    if (!target) {
        co_return;
    }
    if (!pixels) {
        core::log_warn("image", "can't load {}: {}", source, failure);
        target->set_paintable({});
        co_return;
    }
    target->set_paintable(texture_of(*pixels));
}

} // namespace lunebar::bridge
