// One line of Niri's socket, read in one pass: an event Lunebar reads, an error reply, or anything
// else (other events, `{"Ok": ...}` replies). Niri writes `{"Name": content}`; serde's own enum
// reading can't skip a name it doesn't know, so the name is read first and handed to `Event` as
// the variant, where an unknown one is `Event::Ignored` and its content is skipped.
use std::fmt;

use serde::de::value::StrDeserializer;
use serde::de::{
    self, DeserializeSeed, Deserializer, EnumAccess, IgnoredAny, MapAccess, VariantAccess, Visitor,
};
use serde::{Deserialize, forward_to_deserialize_any};

use super::events::Event;

pub enum Line {
    Event(Event),
    Error(String),
    Ignored,
}

impl<'de> Deserialize<'de> for Line {
    fn deserialize<D: Deserializer<'de>>(deserializer: D) -> Result<Self, D::Error> {
        deserializer.deserialize_map(LineVisitor)
    }
}

struct LineVisitor;

impl<'de> Visitor<'de> for LineVisitor {
    type Value = Line;

    fn expecting(&self, f: &mut fmt::Formatter) -> fmt::Result {
        f.write_str("an object with one key")
    }

    fn visit_map<A: MapAccess<'de>>(self, mut map: A) -> Result<Line, A::Error> {
        let name: String =
            map.next_key()?.ok_or_else(|| de::Error::custom("an object with no key"))?;
        let line = if name == "Err" {
            Line::Error(map.next_value()?)
        } else {
            match map.next_value_seed(EventNamed(&name)) {
                Ok(Event::Ignored) => Line::Ignored,
                Ok(event) => Line::Event(event),
                Err(e) => return Err(de::Error::custom(format!("bad {name}: {e}"))),
            }
        };
        while map.next_entry::<IgnoredAny, IgnoredAny>()?.is_some() {}
        Ok(line)
    }
}

// Reads the content of the entry `name` as that variant of `Event`.
struct EventNamed<'a>(&'a str);

impl<'de> DeserializeSeed<'de> for EventNamed<'_> {
    type Value = Event;

    fn deserialize<D: Deserializer<'de>>(self, content: D) -> Result<Event, D::Error> {
        Event::deserialize(Tagged { name: self.0, content })
    }
}

// A deserializer that is an enum: `name` the variant, `content` what it holds.
struct Tagged<'a, D> {
    name: &'a str,
    content: D,
}

impl<'de, D: Deserializer<'de>> Deserializer<'de> for Tagged<'_, D> {
    type Error = D::Error;

    fn deserialize_enum<V: Visitor<'de>>(
        self,
        _: &'static str,
        _: &'static [&'static str],
        visitor: V,
    ) -> Result<V::Value, D::Error> {
        visitor.visit_enum(self)
    }

    fn deserialize_any<V: Visitor<'de>>(self, _: V) -> Result<V::Value, D::Error> {
        Err(de::Error::custom("expected an event"))
    }

    forward_to_deserialize_any! {
        bool i8 i16 i32 i64 i128 u8 u16 u32 u64 u128 f32 f64 char str string bytes byte_buf
        option unit unit_struct newtype_struct seq tuple tuple_struct map struct identifier
        ignored_any
    }
}

impl<'de, D: Deserializer<'de>> EnumAccess<'de> for Tagged<'_, D> {
    type Error = D::Error;
    type Variant = Content<D>;

    fn variant_seed<V: DeserializeSeed<'de>>(
        self,
        seed: V,
    ) -> Result<(V::Value, Content<D>), D::Error> {
        let variant = seed.deserialize(StrDeserializer::<D::Error>::new(self.name))?;
        Ok((variant, Content(self.content)))
    }
}

struct Content<D>(D);

impl<'de, D: Deserializer<'de>> VariantAccess<'de> for Content<D> {
    type Error = D::Error;

    // The variant for names `Event` doesn't have: whatever it holds is skipped.
    fn unit_variant(self) -> Result<(), D::Error> {
        IgnoredAny::deserialize(self.0).map(|_| ())
    }

    fn newtype_variant_seed<T: DeserializeSeed<'de>>(self, seed: T) -> Result<T::Value, D::Error> {
        seed.deserialize(self.0)
    }

    fn tuple_variant<V: Visitor<'de>>(self, len: usize, visitor: V) -> Result<V::Value, D::Error> {
        self.0.deserialize_tuple(len, visitor)
    }

    fn struct_variant<V: Visitor<'de>>(
        self,
        fields: &'static [&'static str],
        visitor: V,
    ) -> Result<V::Value, D::Error> {
        self.0.deserialize_struct("", fields, visitor)
    }
}
