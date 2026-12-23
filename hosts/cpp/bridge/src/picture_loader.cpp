#include "picture_loader.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"

#include <memory>
#include <optional>
#include <utility>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;

namespace {

template <auto Free> struct Deleter {
    void operator()(auto* object) const noexcept { Free(object); }
};
template <typename T, auto Free> using Owned = std::unique_ptr<T, Deleter<Free>>;

using OwnedGError = Owned<GError, g_error_free>;

/// A decoded image: what a `GdkMemoryTexture` is made from. `GBytes` is shared between threads, not
/// copied, into the texture.
struct Pixels {
    int width;
    int height;
    GdkMemoryFormat format;
    gsize stride;
    std::shared_ptr<GBytes> data;
};

// Runs on a pool thread: GDK textures decode without a display.
Pixels decode(const std::string& source) {
    const Owned<GFile, g_object_unref> file(g_file_new_for_commandline_arg(source.c_str()));
    GError* raw = nullptr;
    const Owned<GdkTexture, g_object_unref> texture(gdk_texture_new_from_file(file.get(), &raw));
    if (!texture) {
        const OwnedGError error(raw);
        throw core::Error::failed(error->message);
    }
    const Owned<GdkTextureDownloader, gdk_texture_downloader_free> downloader(
        gdk_texture_downloader_new(texture.get()));
    gdk_texture_downloader_set_format(downloader.get(), GDK_MEMORY_R8G8B8A8_PREMULTIPLIED);
    gsize stride = 0;
    std::shared_ptr<GBytes> data(gdk_texture_downloader_download_bytes(downloader.get(), &stride),
                                 g_bytes_unref);
    return {gdk_texture_get_width(texture.get()), gdk_texture_get_height(texture.get()),
            gdk_texture_downloader_get_format(downloader.get()), stride, std::move(data)};
}

Owned<GdkTexture, g_object_unref> texture_of(const Pixels& pixels) {
    return Owned<GdkTexture, g_object_unref>(gdk_memory_texture_new(
        pixels.width, pixels.height, pixels.format, pixels.data.get(), pixels.stride));
}

void empty(GtkPicture* picture) {
    gtk_picture_set_paintable(picture, nullptr);
}

} // namespace

class PictureLoader::WeakPicture {
public:
    explicit WeakPicture(GtkPicture* picture) { g_weak_ref_init(&ref_, picture); }
    ~WeakPicture() { g_weak_ref_clear(&ref_); }
    WeakPicture(const WeakPicture&) = delete;
    WeakPicture& operator=(const WeakPicture&) = delete;

    /// The picture, held for the caller, or null once it is gone.
    [[nodiscard]] Owned<GtkPicture, g_object_unref> get() {
        return Owned<GtkPicture, g_object_unref>(static_cast<GtkPicture*>(g_weak_ref_get(&ref_)));
    }

private:
    GWeakRef ref_;
};

void PictureLoader::set_file(std::uint32_t id, GtkPicture* picture, const Value& value) {
    if (!value.is_null() && !value.as_str()) {
        throw HostError::invalid("GtkPicture.file: expected a path or URI");
    }
    const auto token = ++counter_;
    const auto source = value.as_str();
    if (!source) {
        latest_.erase(id);
        empty(picture);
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
        empty(target.get());
        co_return;
    }
    const auto texture = texture_of(*pixels);
    gtk_picture_set_paintable(target.get(), GDK_PAINTABLE(texture.get()));
}

} // namespace lunebar::bridge
