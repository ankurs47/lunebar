// D-Bus values for `bar.dbus` as JSON: a GVariant becomes the JSON JS parses, and JSON from JS
// becomes a GVariant of the type introspection gave.
use gtk::glib::variant::{ObjectPath, Signature};
use gtk::glib::{Variant, VariantClass, VariantTy};
use serde_json::{Map, Number, Value as Json};

/// `value` as JSON: numbers, strings (object paths and signatures too), arrays (tuples too),
/// objects for dictionaries, `null` for an empty maybe; a variant is unboxed.
pub fn to_json(value: &Variant) -> Json {
    match value.classify() {
        VariantClass::Boolean => Json::Bool(value.get::<bool>().unwrap_or_default()),
        VariantClass::String | VariantClass::ObjectPath | VariantClass::Signature => {
            Json::String(value.str().unwrap_or_default().to_owned())
        }
        VariantClass::Variant => value.as_variant().map_or(Json::Null, |inner| to_json(&inner)),
        VariantClass::Maybe => value.as_maybe().map_or(Json::Null, |inner| to_json(&inner)),
        VariantClass::Array if value.type_().element().is_dict_entry() => dictionary(value),
        VariantClass::Array | VariantClass::Tuple | VariantClass::DictEntry => {
            Json::Array(value.iter().map(|child| to_json(&child)).collect())
        }
        _ => number(value),
    }
}

fn dictionary(value: &Variant) -> Json {
    let mut entries = Map::new();
    for entry in value.iter() {
        let key = entry.child_value(0);
        let name = key.str().map_or_else(|| to_json(&key).to_string(), str::to_owned);
        entries.insert(name, to_json(&entry.child_value(1)));
    }
    Json::Object(entries)
}

fn number(value: &Variant) -> Json {
    let int = |n: i64| Json::Number(n.into());
    match value.classify() {
        VariantClass::Byte => int(value.get::<u8>().unwrap_or_default().into()),
        VariantClass::Int16 => int(value.get::<i16>().unwrap_or_default().into()),
        VariantClass::Uint16 => int(value.get::<u16>().unwrap_or_default().into()),
        VariantClass::Int32 => int(value.get::<i32>().unwrap_or_default().into()),
        VariantClass::Uint32 => int(value.get::<u32>().unwrap_or_default().into()),
        VariantClass::Int64 => int(value.get::<i64>().unwrap_or_default()),
        VariantClass::Uint64 => Json::Number(value.get::<u64>().unwrap_or_default().into()),
        VariantClass::Double => Number::from_f64(value.get::<f64>().unwrap_or_default())
            .map_or(Json::Null, Json::Number),
        // A file descriptor's index means nothing to JS.
        _ => Json::Null,
    }
}

/// `value` as a GVariant of type `ty`; the error names what didn't fit.
pub fn from_json(value: &Json, ty: &VariantTy) -> Result<Variant, String> {
    // GLib aborts building a value of a type like `*` or `a?`.
    if !ty.is_definite() {
        return Err(format!("can't send a value of type {ty}"));
    }
    if ty.is_basic() {
        return basic(value, ty);
    }
    if ty == VariantTy::VARIANT {
        return Ok(Variant::from_variant(&from_json(value, guessed(value)?)?));
    }
    if ty.is_maybe() {
        return match value {
            Json::Null => Ok(Variant::from_none(ty.element())),
            _ => Ok(Variant::from_some(&from_json(value, ty.element())?)),
        };
    }
    if ty.is_array() {
        return array(value, ty);
    }
    if ty.is_tuple() {
        return tuple(value, ty);
    }
    Err(format!("can't send a value of type {ty}"))
}

fn basic(value: &Json, ty: &VariantTy) -> Result<Variant, String> {
    let wrong = || format!("{value} doesn't fit D-Bus type {ty}");
    let int = || value.as_i64().ok_or_else(wrong);
    let fit = |n: Option<Variant>| n.ok_or_else(wrong);
    match ty.as_str() {
        "b" => value.as_bool().map(Variant::from).ok_or_else(wrong),
        "y" => fit(u8::try_from(int()?).ok().map(Variant::from)),
        "n" => fit(i16::try_from(int()?).ok().map(Variant::from)),
        "q" => fit(u16::try_from(int()?).ok().map(Variant::from)),
        "i" => fit(i32::try_from(int()?).ok().map(Variant::from)),
        "u" => fit(u32::try_from(int()?).ok().map(Variant::from)),
        "x" => int().map(Variant::from),
        "t" => value.as_u64().map(Variant::from).ok_or_else(wrong),
        "d" => value.as_f64().map(Variant::from).ok_or_else(wrong),
        "s" => value.as_str().map(Variant::from).ok_or_else(wrong),
        "o" => fit(value
            .as_str()
            .and_then(|s| ObjectPath::try_from(s.to_owned()).ok())
            .map(Into::into)),
        "g" => {
            fit(value.as_str().and_then(|s| Signature::try_from(s.to_owned()).ok()).map(Into::into))
        }
        _ => Err(format!("can't send a value of type {ty}")),
    }
}

/// The type a value sent as a variant gets: what JSON says it is.
fn guessed(value: &Json) -> Result<&'static VariantTy, String> {
    let signature = match value {
        Json::Bool(_) => "b",
        Json::Number(n) if n.as_i64().is_some_and(|n| i32::try_from(n).is_ok()) => "i",
        Json::Number(n) if n.is_i64() => "x",
        Json::Number(_) => "d",
        Json::String(_) => "s",
        Json::Array(_) => "av",
        Json::Object(_) => "a{sv}",
        Json::Null => return Err("null can't be sent as a variant".into()),
    };
    VariantTy::new(signature).map_err(|e| e.to_string())
}

fn array(value: &Json, ty: &VariantTy) -> Result<Variant, String> {
    let element = ty.element();
    let items: Vec<Variant> = if element.is_dict_entry() {
        let Json::Object(entries) = value else { return Err(format!("{value} is not an object")) };
        let entry = |(key, value): (&String, &Json)| -> Result<Variant, String> {
            let key = dict_key(key, element.key())?;
            Ok(Variant::from_dict_entry(&key, &from_json(value, element.value())?))
        };
        entries.iter().map(entry).collect::<Result<_, _>>()?
    } else {
        let Json::Array(values) = value else { return Err(format!("{value} is not an array")) };
        values.iter().map(|v| from_json(v, element)).collect::<Result<_, _>>()?
    };
    Ok(Variant::array_from_iter_with_type(element, items))
}

/// A JSON object's key as a dictionary key: numbers and booleans are parsed from the string.
fn dict_key(key: &str, ty: &VariantTy) -> Result<Variant, String> {
    let text = Json::String(key.to_owned());
    match ty.as_str() {
        "s" | "o" | "g" => basic(&text, ty),
        _ => basic(&serde_json::from_str(key).unwrap_or(text), ty),
    }
}

fn tuple(value: &Json, ty: &VariantTy) -> Result<Variant, String> {
    let Json::Array(values) = value else { return Err(format!("{value} is not an array")) };
    let types: Vec<&VariantTy> = std::iter::successors(ty.first(), |t| t.next()).collect();
    if values.len() != types.len() {
        return Err(format!("{value} doesn't have {} items", types.len()));
    }
    let items = values.iter().zip(types).map(|(v, t)| from_json(v, t));
    Ok(Variant::tuple_from_iter(items.collect::<Result<Vec<_>, _>>()?))
}

/// The parameters of a call as one tuple, typed by `signatures`.
pub fn arguments(values: &[Json], signatures: &[String]) -> Result<Variant, String> {
    if values.len() != signatures.len() {
        let n = signatures.len();
        return Err(format!(
            "takes {n} argument{}, not {}",
            if n == 1 { "" } else { "s" },
            values.len()
        ));
    }
    let typed = values.iter().zip(signatures).map(|(value, signature)| {
        let ty = VariantTy::new(signature).map_err(|_| format!("a bad signature: {signature}"))?;
        from_json(value, ty)
    });
    Ok(Variant::tuple_from_iter(typed.collect::<Result<Vec<_>, _>>()?))
}

/// What a call answered: each value of the reply tuple.
pub fn results(reply: &Variant) -> Vec<Json> {
    reply.iter().map(|child| to_json(&child)).collect()
}

#[cfg(test)]
#[path = "variant_tests.rs"]
mod tests;
