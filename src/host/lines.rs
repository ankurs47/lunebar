// Line streams (api.md, "Streams are read in Rust"): `bar.socket` and `bar.process` read their input
// here, split it into lines, and hand JS each read's complete lines as one batch, so a burst of
// events is one crossing into JS.
use gtk::gio::prelude::*;
use gtk::{gio, glib};

const CHUNK: usize = 64 * 1024;
/// The longest line kept waiting for its `\n`; a longer one is passed on as it is, split there, so
/// a child that never ends a line can't fill memory.
const MAX_LINE: usize = 1024 * 1024;

/// Splits bytes into lines across reads: `\n` ends a line, a trailing `\r` is dropped, invalid
/// UTF-8 is replaced.
#[derive(Default)]
pub struct LineSplitter {
    partial: Vec<u8>,
}

impl LineSplitter {
    /// The lines `chunk` completes, joined by `\n`.
    pub fn push(&mut self, chunk: &[u8]) -> Option<String> {
        self.partial.extend_from_slice(chunk);
        let mut batch = None;
        if let Some(last) = self.partial.iter().rposition(|&b| b == b'\n') {
            let rest = self.partial.split_off(last + 1);
            let complete = std::mem::replace(&mut self.partial, rest);
            for line in complete[..last].split(|&b| b == b'\n') {
                append(&mut batch, line);
            }
        }
        if self.partial.len() > MAX_LINE {
            append(&mut batch, &std::mem::take(&mut self.partial));
        }
        batch
    }

    /// What is left at the end of the input, as a last line.
    pub fn finish(&mut self) -> Option<String> {
        let rest = std::mem::take(&mut self.partial);
        (!rest.is_empty()).then(|| line_text(&rest).into_owned())
    }
}

fn append(batch: &mut Option<String>, line: &[u8]) {
    match batch {
        Some(text) => {
            text.push('\n');
            text.push_str(&line_text(line));
        }
        None => *batch = Some(line_text(line).into_owned()),
    }
}

fn line_text(bytes: &[u8]) -> std::borrow::Cow<'_, str> {
    let bytes = bytes.strip_suffix(b"\r").unwrap_or(bytes);
    String::from_utf8_lossy(bytes)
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
        if let Some(lines) = splitter.push(&chunk) {
            on_lines(lines);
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
        assert_eq!(s.push(b"a\nb").as_deref(), Some("a"));
        assert_eq!(s.push(b"c\r\nd\n\n").as_deref(), Some("bc\nd\n"));
        assert_eq!(s.push(b"tail"), None);
        assert_eq!(s.finish().as_deref(), Some("tail"));
        assert_eq!(s.finish(), None);
    }

    #[test]
    fn invalid_utf8_is_replaced() {
        assert_eq!(LineSplitter::default().push(b"\xff\n").as_deref(), Some("\u{fffd}"));
    }

    #[test]
    fn a_line_that_never_ends_is_passed_on_at_the_cap() {
        let mut s = LineSplitter::default();
        assert_eq!(s.push(&vec![b'x'; MAX_LINE]), None);
        let batch = s.push(b"y").unwrap();
        assert_eq!(batch.len(), MAX_LINE + 1);
        assert_eq!(s.finish(), None);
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
