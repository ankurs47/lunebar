// Plain `Value`s to and from JS values: what crosses between the host and JS.
use rquickjs::{Ctx, Object};

use super::JsValue;
use crate::value::Value;

// Plain values nest this deep at most; a deeper (or cyclic) one is an error, not a stack overflow.
const MAX_DEPTH: usize = 64;

pub(super) fn from_js(value: &JsValue) -> Result<Value, String> {
    from_js_at(value, 0)
}

fn from_js_at(value: &JsValue, depth: usize) -> Result<Value, String> {
    if depth > MAX_DEPTH {
        return Err(format!("a value nested more than {MAX_DEPTH} deep (or a cycle)"));
    }
    if let Some(plain) = scalar(value) {
        return plain;
    }
    if let Some(array) = value.as_array() {
        return array
            .iter::<JsValue>()
            .map(|v| from_js_at(&v.map_err(|e| e.to_string())?, depth + 1))
            .collect::<Result<_, _>>()
            .map(Value::Array);
    }
    if value.is_function() {
        return Err("a function can't cross to the host; pass a callback id".into());
    }
    let Some(object) = value.as_object() else {
        return Err(format!("can't pass a {}", value.type_name()));
    };
    let fields = object.props::<String, JsValue>().map(|entry| {
        let (key, v) = entry.map_err(|e| e.to_string())?;
        Ok((key, from_js_at(&v, depth + 1)?))
    });
    fields.collect::<Result<_, String>>().map(Value::Object)
}

// A null, boolean, number or string; None for anything else.
fn scalar(value: &JsValue) -> Option<Result<Value, String>> {
    if value.is_null() || value.is_undefined() {
        return Some(Ok(Value::Null));
    }
    if let Some(b) = value.as_bool() {
        return Some(Ok(Value::Bool(b)));
    }
    if let Some(i) = value.as_int() {
        return Some(Ok(Value::Int(i.into())));
    }
    if let Some(f) = value.as_float() {
        return Some(Ok(Value::Float(f)));
    }
    let s = value.as_string()?;
    Some(s.to_string().map(Value::String).map_err(|e| e.to_string()))
}

pub(super) fn to_js<'js>(ctx: &Ctx<'js>, value: &Value) -> rquickjs::Result<JsValue<'js>> {
    Ok(match value {
        Value::Null => JsValue::new_null(ctx.clone()),
        Value::Bool(b) => JsValue::new_bool(ctx.clone(), *b),
        Value::Int(i) => match i32::try_from(*i) {
            Ok(small) => JsValue::new_int(ctx.clone(), small),
            Err(_) => JsValue::new_float(ctx.clone(), *i as f64),
        },
        Value::Float(f) => JsValue::new_float(ctx.clone(), *f),
        Value::String(s) => rquickjs::String::from_str(ctx.clone(), s)?.into_value(),
        Value::Json(s) => ctx.json_parse(s.as_bytes())?,
        Value::Array(items) => {
            let array = rquickjs::Array::new(ctx.clone())?;
            for (i, item) in items.iter().enumerate() {
                array.set(i, to_js(ctx, item)?)?;
            }
            array.into_value()
        }
        Value::Object(fields) => {
            let object = Object::new(ctx.clone())?;
            for (key, v) in fields {
                object.set(key.as_str(), to_js(ctx, v)?)?;
            }
            object.into_value()
        }
    })
}
