// The audio snapshot as `svc.audio`'s field values, in the table's order.
use crate::audio::{Device, Snapshot, Stream};
use crate::engine::Value;

// The fields' values in the table's order.
pub(super) fn values(s: &Snapshot, max_volume: f64) -> Vec<Value> {
    let find = |list: &[Device], id: &Option<String>| {
        id.as_ref().and_then(|id| list.iter().find(|d| &d.id == id)).cloned()
    };
    let (sink, source) = (find(&s.sinks, &s.default_sink), find(&s.sources, &s.default_source));
    let level = |d: &Option<Device>| d.as_ref().and_then(|d| d.volume);
    let muted = |d: &Option<Device>| d.as_ref().is_some_and(|d| d.muted);
    let id = |d: &Option<Device>| Value::from(d.as_ref().map(|d| d.id.as_str()));
    let devices = |list: &[Device], default: &Option<Device>| {
        let is_default = |d: &Device| default.as_ref().is_some_and(|x| x.id == d.id);
        Value::Array(list.iter().map(|d| device(d, is_default(d))).collect())
    };
    vec![
        s.available.into(),
        devices(&s.sinks, &sink),
        devices(&s.sources, &source),
        id(&sink),
        id(&source),
        level(&sink).into(),
        muted(&sink).into(),
        level(&source).into(),
        muted(&source).into(),
        Value::Array(s.streams.iter().map(stream).collect()),
        Value::Array(s.recordings.iter().map(stream).collect()),
        max_volume.into(),
    ]
}

fn device(d: &Device, default: bool) -> Value {
    let port = |p: &crate::audio::Port| {
        Value::object([
            ("id", p.id.as_str().into()),
            ("name", p.name.as_str().into()),
            ("available", p.available.into()),
            ("kind", Value::from(p.kind.as_deref())),
        ])
    };
    Value::object([
        ("id", d.id.as_str().into()),
        ("name", d.name.as_str().into()),
        ("short_name", d.short_name.as_str().into()),
        ("icon", Value::from(d.icon.as_deref())),
        ("form_factor", Value::from(d.form_factor.as_deref())),
        ("volume", d.volume.into()),
        ("muted", d.muted.into()),
        ("default", default.into()),
        ("ports", Value::Array(d.ports.iter().map(port).collect())),
        ("port", Value::from(d.port.as_deref())),
    ])
}

fn stream(st: &Stream) -> Value {
    Value::object([
        ("id", st.id.into()),
        ("app", Value::from(st.app.as_deref())),
        ("app_id", Value::from(st.app_id.as_deref())),
        ("title", Value::from(st.title.as_deref())),
        ("volume", st.volume.into()),
        ("muted", st.muted.into()),
        ("device", Value::from(st.device.as_deref())),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn without_a_default_device_its_level_is_unknown() {
        let s = Snapshot {
            sinks: vec![Device { id: "a".into(), ..Device::default() }],
            ..Snapshot::default()
        };
        let v = values(&s, 100.0);
        assert_eq!(v[3], Value::Null, "sink");
        assert_eq!(v[5], Value::Null, "volume");
        let Value::Array(sinks) = &v[1] else { panic!("sinks") };
        assert_eq!(*sinks[0].get("default"), Value::from(false));
    }
}
