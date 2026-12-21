// Reading properties by name, typed: from a `Props` map, or a function that looks them up (a
// proxy's cache, a `GetAll` reply read one way or another).
use gtk::glib::{self, variant::FromVariant};

use super::Props;

pub trait Properties {
    fn get(&self, name: &str) -> Option<glib::Variant>;

    /// The property as `T`; `None` when missing or of another type.
    fn value<T: FromVariant>(&self, name: &str) -> Option<T> {
        Properties::get(self, name)?.get()
    }

    /// A string property, `None` when missing or empty.
    fn text(&self, name: &str) -> Option<String> {
        self.value::<String>(name).filter(|s| !s.is_empty())
    }
}

impl<F: Fn(&str) -> Option<glib::Variant>> Properties for F {
    fn get(&self, name: &str) -> Option<glib::Variant> {
        self(name)
    }
}

impl Properties for Props {
    fn get(&self, name: &str) -> Option<glib::Variant> {
        std::collections::HashMap::get(self, name).cloned()
    }
}

#[cfg(test)]
mod tests {
    use glib::variant::ToVariant;

    use super::*;

    #[test]
    fn typed_and_text_reads() {
        let props = Props::from([("n".into(), 5u32.to_variant()), ("e".into(), "".to_variant())]);
        assert_eq!(props.value::<u32>("n"), Some(5));
        assert_eq!(props.value::<String>("n"), None, "another type");
        assert_eq!(props.text("e"), None, "empty");
        let looked_up = |name: &str| (name == "s").then(|| "x".to_variant());
        assert_eq!(looked_up.text("s").as_deref(), Some("x"));
    }
}
