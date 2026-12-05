// Line streams (api.md, "Streams are read in Rust"): `bar.socket` and `bar.process` read their input
// here, split it into lines, and hand JS each read's complete lines as one batch, so a burst of
// events is one crossing into JS.
use gtk::gio::prelude::*;
use gtk::{gio, glib};

const CHUNK: usize = 64 * 1024;

/// Splits bytes into lines across reads: `\n` ends a line, a trailing `\r` is dropped, invalid
/// UTF-8 is replaced.
#[derive(Default)]
pub struct LineSplitter {
    partial: Vec<u8>,
}

impl LineSplitter {
    /// The lines `chunk` completes.
    pub fn push(&mut self, chunk: &[u8]) -> Vec<String> {
        self.partial.extend_from_slice(chunk);
        let Some(last) = self.partial.iter().rposition(|&b| b == b'\n') else { return Vec::new() };
        let rest = self.partial.split_off(last + 1);
        let complete = std::mem::replace(&mut self.partial, rest);
        complete[..last].split(|&b| b == b'\n').map(line_text).collect()
    }

    /// What is left at the end of the input, as a last line.
    pub fn finish(&mut self) -> Option<String> {
        let rest = std::mem::take(&mut self.partial);
        (!rest.is_empty()).then(|| line_text(&rest))
    }
}

fn line_text(bytes: &[u8]) -> String {
    let bytes = bytes.strip_suffix(b"\r").unwrap_or(bytes);
    String::from_utf8_lossy(bytes).into_owned()
}

/// Reads `input` to its end, calling `on_lines` with each read's complete lines joined by `\n`.
pub async fn pump(
    input: gio::InputStream,
    mut on_lines: impl FnMut(String),
) -> Result<(), glib::Error> {
    let mut splitter = LineSplitter::default();
    loop {
        let chunk = input.read_bytes_future(CHUNK, glib::Priority::DEFAULT).await?;
        if chunk.is_empty() {
            break;
        }
        let lines = splitter.push(&chunk);
        if !lines.is_empty() {
            on_lines(lines.join("\n"));
        }
    }
    if let Some(last) = splitter.finish() {
        on_lines(last);
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lines_complete_across_chunks() {
        let mut s = LineSplitter::default();
        assert_eq!(s.push(b"a\nb"), ["a"]);
        assert_eq!(s.push(b"c\r\nd\n\n"), ["bc", "d", ""]);
        assert_eq!(s.push(b"tail"), Vec::<String>::new());
        assert_eq!(s.finish().as_deref(), Some("tail"));
        assert_eq!(s.finish(), None);
    }

    #[test]
    fn invalid_utf8_is_replaced() {
        assert_eq!(LineSplitter::default().push(b"\xff\n"), ["\u{fffd}"]);
    }

    #[test]
    fn pump_batches_each_read() {
        let input =
            gio::MemoryInputStream::from_bytes(&glib::Bytes::from_static(b"one\ntwo\nthree"));
        let mut batches = Vec::new();
        glib::MainContext::new().block_on(pump(input.upcast(), |b| batches.push(b))).unwrap();
        assert_eq!(batches, ["one\ntwo", "three"]);
    }
}
