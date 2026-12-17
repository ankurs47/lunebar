// The request id of a WebSocket message (`bar.ws`'s `request_id`), read without parsing the rest:
// each other value of the top-level object is skipped, not built, and the scan stops at the id.
use std::borrow::Cow;
use std::fmt;

use serde::de::{self, DeserializeSeed, IgnoredAny, MapAccess, SeqAccess, Visitor};

/// An id as a JSON number or string, the only kinds a protocol numbers its requests with.
#[derive(Debug, PartialEq)]
pub enum FrameId {
    Number(f64),
    Text(String),
}

/// The value of `field` in the top-level object of `text`; none when `text` isn't a JSON object
/// or has no such number or string.
pub fn find(text: &str, field: &str) -> Option<FrameId> {
    let mut found = None;
    let scan = Scan { field, found: &mut found };
    // Stopping at the id leaves the rest unread, which `deserialize_map` reports as an error:
    // `found` is what counts.
    let _ =
        serde::Deserializer::deserialize_map(&mut serde_json::Deserializer::from_str(text), scan);
    found
}

struct Scan<'a> {
    field: &'a str,
    found: &'a mut Option<FrameId>,
}

impl<'de> Visitor<'de> for Scan<'_> {
    type Value = ();

    fn expecting(&self, f: &mut fmt::Formatter) -> fmt::Result {
        f.write_str("an object")
    }

    fn visit_map<A: MapAccess<'de>>(self, mut map: A) -> Result<(), A::Error> {
        while let Some(key) = map.next_key::<Cow<str>>()? {
            if key != self.field {
                map.next_value::<IgnoredAny>()?;
                continue;
            }
            *self.found = map.next_value_seed(IdSeed)?;
            return Err(de::Error::custom("found"));
        }
        Ok(())
    }
}

// Reads one value: a number or a string is an id, any other kind none.
struct IdSeed;

impl<'de> DeserializeSeed<'de> for IdSeed {
    type Value = Option<FrameId>;

    fn deserialize<D: de::Deserializer<'de>>(
        self,
        deserializer: D,
    ) -> Result<Self::Value, D::Error> {
        deserializer.deserialize_any(self)
    }
}

impl<'de> Visitor<'de> for IdSeed {
    type Value = Option<FrameId>;

    fn expecting(&self, f: &mut fmt::Formatter) -> fmt::Result {
        f.write_str("any value")
    }

    fn visit_u64<E>(self, n: u64) -> Result<Self::Value, E> {
        Ok(Some(FrameId::Number(n as f64)))
    }

    fn visit_i64<E>(self, n: i64) -> Result<Self::Value, E> {
        Ok(Some(FrameId::Number(n as f64)))
    }

    fn visit_f64<E>(self, n: f64) -> Result<Self::Value, E> {
        Ok(Some(FrameId::Number(n)))
    }

    fn visit_str<E>(self, s: &str) -> Result<Self::Value, E> {
        Ok(Some(FrameId::Text(s.to_owned())))
    }

    fn visit_bool<E>(self, _: bool) -> Result<Self::Value, E> {
        Ok(None)
    }

    fn visit_unit<E>(self) -> Result<Self::Value, E> {
        Ok(None)
    }

    fn visit_map<A: MapAccess<'de>>(self, mut map: A) -> Result<Self::Value, A::Error> {
        while map.next_entry::<IgnoredAny, IgnoredAny>()?.is_some() {}
        Ok(None)
    }

    fn visit_seq<A: SeqAccess<'de>>(self, mut seq: A) -> Result<Self::Value, A::Error> {
        while seq.next_element::<IgnoredAny>()?.is_some() {}
        Ok(None)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn finds_a_number_or_a_string_id_at_the_top() {
        assert_eq!(find(r#"{"id": 4, "type": "result"}"#, "id"), Some(FrameId::Number(4.0)));
        assert_eq!(find(r#"{"type":"x","id":"abc"}"#, "id"), Some(FrameId::Text("abc".into())));
        assert_eq!(find(r#"{"seq": 7}"#, "seq"), Some(FrameId::Number(7.0)));
    }

    #[test]
    fn skips_nested_values_and_ignores_ids_inside_them() {
        let text = r#"{"event": {"id": 1, "list": [1, {"id": 2}]}, "id": 9}"#;
        assert_eq!(find(text, "id"), Some(FrameId::Number(9.0)));
        assert_eq!(find(r#"{"event": {"id": 1}}"#, "id"), None);
    }

    #[test]
    fn finds_none_in_what_is_not_an_object_or_has_no_usable_id() {
        let texts = [
            "[1]",
            "\"id\"",
            "plain",
            "",
            r#"{"id": null}"#,
            r#"{"id": [1]}"#,
            r#"{"id": {"a": 1}}"#,
            r#"{"id": true}"#,
        ];
        for text in texts {
            assert_eq!(find(text, "id"), None, "{text}");
        }
    }

    #[test]
    fn stops_at_the_id_so_a_broken_rest_of_the_frame_still_has_one() {
        // The scan never reads past the id; JS parses the text if anything needs the object.
        assert_eq!(find(r#"{"id": 1, broken"#, "id"), Some(FrameId::Number(1.0)));
    }
}
