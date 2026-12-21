// A brightness backend for tests and `lunebar --test`: the test sets the displays and reads back
// what was followed and asked for. A level asked for is applied, as the hardware would confirm it.
use super::{Backend, Display, Follow, Kind, Snapshot};
use crate::services::core::source::{FakeSource, Write};
use crate::value::Value;

/// Its requests are `(id, level)` pairs, and `("ddc", 0 or 1)` for `use_ddc`.
pub type Fake = FakeSource<Snapshot, Follow, (String, u32)>;

impl Backend for Fake {
    fn set_level(&self, id: &str, level: u32) -> Write {
        self.record((id.to_owned(), level));
        self.update(|s| {
            for d in s.displays.iter_mut().filter(|d| d.id == id) {
                d.level = Some(level);
            }
        });
        Box::pin(std::future::ready(Ok(())))
    }

    fn use_ddc(&self, on: bool) {
        self.record(("ddc".to_owned(), on.into()));
    }
}

/// A snapshot from a test's plain object: `{ displays: [{ id, name, kind, level, output }] }`.
pub fn snapshot_of(v: &Value) -> Snapshot {
    let Value::Array(items) = v.get("displays") else { return Snapshot::default() };
    Snapshot { displays: items.iter().map(display_of).collect() }
}

fn display_of(v: &Value) -> Display {
    let kind = match v.get("kind").as_str() {
        Some("ddc") => Kind::Ddc,
        _ => Kind::Backlight,
    };
    let level = v.get("level").as_f64().map(|l| l.clamp(0.0, 100.0).round() as u32);
    Display {
        id: v.string("id").unwrap_or_default(),
        name: v.string("name").unwrap_or_default(),
        kind,
        level,
        output: v.string("output"),
    }
}
