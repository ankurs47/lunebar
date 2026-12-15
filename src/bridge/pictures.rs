// A picture's `file`, decoded on the pool (widgets.md): a cover art file takes tens of
// milliseconds to decode, which would hold up a frame on every track change. The main thread gets
// the pixels and wraps them in a texture.
use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::rc::Rc;

use gtk::prelude::*;
use gtk::{gdk, gio, glib};

use super::Bridge;
use crate::engine::{HostError, Value};
use crate::host::pool;

/// The newest load asked of each picture, by widget id; an older one that finishes later is dropped.
#[derive(Default)]
pub(super) struct Pictures {
    latest: Rc<RefCell<HashMap<u32, u64>>>,
    counter: Cell<u64>,
}

// A decoded image: what a `gdk::MemoryTexture` is made from, which can cross threads.
struct Pixels {
    width: i32,
    height: i32,
    format: gdk::MemoryFormat,
    stride: usize,
    data: Vec<u8>,
}

/// Starts showing `value` (a path, a URI or null) in `picture`; the picture keeps what it shows
/// until the new image is ready.
pub(super) fn set_file(
    b: &Bridge,
    id: u32,
    picture: &gtk::Picture,
    value: &Value,
) -> Result<(), HostError> {
    let source = match value {
        Value::Null => None,
        v => Some(
            v.as_str()
                .ok_or_else(|| HostError::invalid("gtk.Picture.file: expected a path or URI"))?,
        ),
    };
    let token = b.pictures.counter.get() + 1;
    b.pictures.counter.set(token);
    let Some(source) = source else {
        b.pictures.latest.borrow_mut().remove(&id);
        picture.set_paintable(gdk::Paintable::NONE);
        return Ok(());
    };
    b.pictures.latest.borrow_mut().insert(id, token);
    let (latest, picture, source) =
        (b.pictures.latest.clone(), picture.downgrade(), source.to_owned());
    glib::spawn_future_local(async move {
        let wanted = source.clone();
        let pixels = pool::run(move || decode(&wanted)).await;
        if latest.borrow().get(&id) != Some(&token) {
            return;
        }
        latest.borrow_mut().remove(&id);
        let Some(picture) = picture.upgrade() else { return };
        match pixels {
            Ok(Ok(pixels)) => picture.set_paintable(Some(&pixels.texture())),
            Ok(Err(e)) => {
                log::warn!(target: "image", "can't load {source}: {e}");
                picture.set_paintable(gdk::Paintable::NONE);
            }
            Err(e) => log::warn!(target: "image", "can't load {source}: {e}"),
        }
    });
    Ok(())
}

// Runs on a pool thread: GDK textures decode without a display.
fn decode(source: &str) -> Result<Pixels, glib::Error> {
    let file = if source.contains("://") {
        gio::File::for_uri(source)
    } else {
        gio::File::for_path(source)
    };
    let texture = gdk::Texture::from_file(&file)?;
    let mut downloader = gdk::TextureDownloader::new(&texture);
    downloader.set_format(gdk::MemoryFormat::R8g8b8a8Premultiplied);
    let (bytes, stride) = downloader.download_bytes();
    Ok(Pixels {
        width: texture.width(),
        height: texture.height(),
        format: downloader.format(),
        stride,
        data: bytes.to_vec(),
    })
}

impl Pixels {
    fn texture(&self) -> gdk::Texture {
        gdk::MemoryTexture::new(
            self.width,
            self.height,
            self.format,
            &glib::Bytes::from(&self.data[..]),
            self.stride,
        )
        .upcast()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::temp_dir;

    fn png(dir: &std::path::Path, side: i32) -> String {
        let pixels = vec![200u8; (side * side * 4) as usize];
        let texture = gdk::MemoryTexture::new(
            side,
            side,
            gdk::MemoryFormat::R8g8b8a8,
            &glib::Bytes::from(&pixels[..]),
            side as usize * 4,
        );
        let path = dir.join(format!("{side}.png"));
        std::fs::write(&path, texture.save_to_png_bytes()).expect("a written png");
        path.to_string_lossy().into_owned()
    }

    #[test]
    fn decoding_gives_the_images_size() {
        let dir = temp_dir();
        let pixels = decode(&png(dir.path(), 8)).expect("a decoded png");
        assert_eq!((pixels.width, pixels.height), (8, 8));
        assert_eq!(pixels.texture().width(), 8);
    }

    #[test]
    fn a_missing_file_fails_to_decode() {
        assert!(decode("/nonexistent/cover.png").is_err());
    }
}
