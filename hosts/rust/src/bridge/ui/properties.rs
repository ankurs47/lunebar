// GObject properties by name, as plain values: enums by nick, checked against the property's
// type. A dotted name reaches into an object property: `adjustment.value` on a scale.
use gtk::glib::prelude::*;
use gtk::prelude::*;
use gtk::{gio, glib};

use super::super::Bridge;
use crate::ui::widgets::graph::Samples;
use crate::value::{HostError, Value};

/// The object that holds the property `name` and its spec.
pub(super) fn property_spec(
    object: &glib::Object,
    name: &str,
) -> Result<(glib::Object, glib::ParamSpec), HostError> {
    if let Some((holder, rest)) = name.split_once('.') {
        let (_, spec) = property_spec(object, holder)?;
        // glib-rs panics reading a write-only property.
        if !spec.flags().contains(glib::ParamFlags::READABLE) {
            return Err(HostError::invalid(format!("{}.{holder} isn't readable", object.type_())));
        }
        let inner = object.property_value(spec.name()).get::<Option<glib::Object>>().ok().flatten();
        let inner = inner.ok_or_else(|| {
            HostError::invalid(format!("{}.{holder} holds no object", object.type_()))
        })?;
        return property_spec(&inner, rest);
    }
    let spec = object.find_property(&name.replace('_', "-")).ok_or_else(|| {
        HostError::invalid(format!("{} has no property '{name}'", object.type_()))
    })?;
    Ok((object.clone(), spec))
}

pub(super) fn set_property(
    b: &Bridge,
    object: &glib::Object,
    name: &str,
    value: &Value,
) -> Result<(), HostError> {
    let (object, spec) = property_spec(object, name)?;
    check_popover_shown(&object, spec.name(), value)?;
    // glib-rs panics on a read-only or construct-only property; a bug in the JS layer is a TypeError.
    let flags = spec.flags();
    if !flags.contains(glib::ParamFlags::WRITABLE)
        || flags.contains(glib::ParamFlags::CONSTRUCT_ONLY)
    {
        return Err(HostError::invalid(format!("{}.{name} can't be set", object.type_())));
    }
    let converted = to_gvalue(b, spec.value_type(), value).map_err(|expected| {
        HostError::invalid(format!(
            "{}.{name}: expected {expected}, got {}",
            object.type_(),
            value.kind()
        ))
    })?;
    // glib-rs panics, too, on a value outside the property's range (GLib's own check refuses NaN).
    if !spec.value_is_valid(&converted) {
        return Err(HostError::invalid(format!("{}.{name}: out of range", object.type_())));
    }
    object.set_property_from_value(spec.name(), &converted);
    Ok(())
}

// GTK crashes showing a popover whose anchor isn't in a shown window.
fn check_popover_shown(object: &glib::Object, name: &str, value: &Value) -> Result<(), HostError> {
    let Some(popover) = object.downcast_ref::<gtk::Popover>() else { return Ok(()) };
    let anchor_shown = popover.parent().is_some_and(|p| p.is_mapped());
    if name == "visible" && value.as_bool() == Some(true) && !anchor_shown {
        return Err(HostError::invalid("a popover shows only on a shown widget"));
    }
    Ok(())
}

// A plain value as the property type `ty`; Err names what was expected.
fn to_gvalue(b: &Bridge, ty: glib::Type, value: &Value) -> Result<glib::Value, String> {
    let wrong = |what: &str| what.to_owned();
    Ok(match ty {
        t if t == glib::Type::BOOL => {
            value.as_bool().ok_or_else(|| wrong("true or false"))?.to_value()
        }
        t if t == glib::Type::I32 => value
            .as_i64()
            .and_then(|n| i32::try_from(n).ok())
            .ok_or_else(|| wrong("a whole number"))?
            .to_value(),
        t if t == glib::Type::U32 => value
            .as_i64()
            .and_then(|n| u32::try_from(n).ok())
            .ok_or_else(|| wrong("a whole number"))?
            .to_value(),
        t if t == glib::Type::F32 => {
            (value.as_f64().ok_or_else(|| wrong("a number"))? as f32).to_value()
        }
        t if t == glib::Type::F64 => value.as_f64().ok_or_else(|| wrong("a number"))?.to_value(),
        t if t == glib::Type::STRING => match value {
            Value::Null => None::<String>.to_value(),
            v => v.as_str().ok_or_else(|| wrong("a string"))?.to_value(),
        },
        t if t.is_a(glib::Type::ENUM) => enum_value(t, value)?,
        t if t == Samples::static_type() => {
            samples(value).ok_or_else(|| wrong("a list of numbers"))?.to_value()
        }
        t if t.is_a(gio::File::static_type()) => {
            let path = value.as_str().ok_or_else(|| wrong("a path or URI"))?;
            let file = if path.contains("://") {
                gio::File::for_uri(path)
            } else {
                gio::File::for_path(path)
            };
            file.to_value()
        }
        t if t.is_a(gtk::Widget::static_type()) => match value {
            Value::Null => None::<gtk::Widget>.to_value(),
            v => {
                let id = v
                    .as_i64()
                    .and_then(|n| u32::try_from(n).ok())
                    .ok_or_else(|| wrong("a widget"))?;
                b.widget(id).map_err(|e| e.message)?.to_value()
            }
        },
        t => return Err(format!("a value of a type the bridge doesn't convert ({t})")),
    })
}

fn enum_value(ty: glib::Type, value: &Value) -> Result<glib::Value, String> {
    let class = glib::EnumClass::with_type(ty).ok_or_else(|| "an enum".to_owned())?;
    let nicks = || {
        let nicks: Vec<String> =
            class.values().iter().map(|v| format!("'{}'", v.nick().replace('-', "_"))).collect();
        format!("one of {}", nicks.join(", "))
    };
    let nick = value.as_str().map(|s| s.replace('_', "-")).ok_or_else(nicks)?;
    class.to_value_by_nick(&nick).ok_or_else(nicks)
}

fn samples(value: &Value) -> Option<Samples> {
    let Value::Array(items) = value else { return None };
    items.iter().map(Value::as_f64).collect::<Option<_>>().map(Samples)
}

pub(super) fn get_property(object: &glib::Object, name: &str) -> Result<Value, HostError> {
    let (object, spec) = property_spec(object, name)?;
    if !spec.flags().contains(glib::ParamFlags::READABLE) {
        return Err(HostError::invalid(format!("{}.{name} can't be read", object.type_())));
    }
    let value = object.property_value(spec.name());
    Ok(match spec.value_type() {
        t if t == glib::Type::BOOL => value.get::<bool>().ok().into(),
        t if t == glib::Type::I32 => value.get::<i32>().ok().into(),
        t if t == glib::Type::U32 => value.get::<u32>().ok().into(),
        t if t == glib::Type::F32 => value.get::<f32>().ok().map(f64::from).into(),
        t if t == glib::Type::F64 => value.get::<f64>().ok().into(),
        t if t == glib::Type::STRING => value.get::<Option<String>>().ok().flatten().into(),
        t if t.is_a(glib::Type::ENUM) => {
            glib::EnumValue::from_value(&value).map(|(_, v)| v.nick().replace('-', "_")).into()
        }
        t if t == Samples::static_type() => {
            value.get::<Samples>().map(|s| s.0).unwrap_or_default().into()
        }
        t if t.is_a(gio::File::static_type()) => {
            value.get::<Option<gio::File>>().ok().flatten().map(|f| f.uri().to_string()).into()
        }
        t => return Err(HostError::invalid(format!("can't read {name} ({t})"))),
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use glib::subclass::prelude::*;

    mod imp {
        use super::*;
        use std::sync::OnceLock;

        #[derive(Default)]
        pub struct Sink;

        #[glib::object_subclass]
        impl ObjectSubclass for Sink {
            const NAME: &'static str = "LunebarTestSink";
            type Type = super::Sink;
        }

        impl ObjectImpl for Sink {
            fn properties() -> &'static [glib::ParamSpec] {
                static SPECS: OnceLock<Vec<glib::ParamSpec>> = OnceLock::new();
                SPECS.get_or_init(|| {
                    vec![
                        glib::ParamSpecObject::builder::<glib::Object>("hidden")
                            .flags(glib::ParamFlags::WRITABLE)
                            .build(),
                    ]
                })
            }

            fn set_property(&self, _: usize, _: &glib::Value, _: &glib::ParamSpec) {}
        }
    }

    glib::wrapper! {
        pub struct Sink(ObjectSubclass<imp::Sink>);
    }

    #[test]
    fn a_write_only_holder_is_an_error_not_a_panic() {
        let sink: Sink = glib::Object::new();
        let error = property_spec(sink.upcast_ref(), "hidden.anything").unwrap_err();
        assert!(error.message.contains("isn't readable"), "{}", error.message);
    }
}
