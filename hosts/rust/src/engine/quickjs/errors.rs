// Errors across the engine boundary: a thrown JS value as a `JsError`, and a host error thrown
// into JS.
use rquickjs::convert::Coerced;
use rquickjs::{CaughtError, Ctx};

use super::JsValue;
use crate::engine::JsError;

pub(super) fn engine_error(e: rquickjs::Error) -> JsError {
    JsError::plain(format!("the JS engine: {e}"))
}

/// Throws an Error named `name` into JS, a real `TypeError` for that name; the result is what the
/// host function returns. Host functions that throw don't wait, so they never throw an
/// `AbortError` or `PickError`, whose classes host.js gives async failures.
pub(super) fn throw(ctx: &Ctx, name: &str, message: &str) -> rquickjs::Error {
    if name == "TypeError" {
        return rquickjs::Exception::throw_type(ctx, message);
    }
    let make = || -> rquickjs::Result<JsValue> {
        let error = rquickjs::Exception::from_message(ctx.clone(), message)?;
        error.set("name", name)?;
        Ok(error.into_value())
    };
    match make() {
        Ok(error) => ctx.throw(error),
        Err(e) => e,
    }
}

pub(super) fn caught(e: CaughtError) -> JsError {
    match e {
        CaughtError::Exception(ex) => error_of(&ex.into_value()),
        CaughtError::Value(v) => error_of(&v),
        CaughtError::Error(e) => JsError::plain(e.to_string()),
    }
}

// A thrown value as a JsError: an Error's name, message and stack, anything else as text.
pub(super) fn error_of(value: &JsValue) -> JsError {
    let Some(object) = value.as_object().filter(|_| !value.is_function()) else {
        let text = value.get::<Coerced<String>>().map(|s| s.0).unwrap_or_default();
        return JsError {
            name: "Error".into(),
            message: format!("threw {text}"),
            ..JsError::default()
        };
    };
    let text =
        |key: &str| object.get::<_, Option<Coerced<String>>>(key).ok().flatten().map(|s| s.0);
    let stack = text("stack").unwrap_or_default();
    let (file, line) = match (text("fileName"), text("lineNumber").and_then(|l| l.parse().ok())) {
        (Some(file), Some(line)) => (Some(file), line),
        _ => top_frame(&stack).map_or((None, 0), |(f, l)| (Some(f), l)),
    };
    JsError {
        name: text("name").unwrap_or_else(|| "Error".into()),
        message: text("message").unwrap_or_default(),
        stack,
        file,
        line,
    }
}

/// The file and line of a QuickJS stack's first frame: `    at f (file:12:3)` or `    at file:12:3`.
fn top_frame(stack: &str) -> Option<(String, u32)> {
    stack.lines().find_map(|frame| {
        let at = frame.trim().strip_prefix("at ")?;
        let place = at.rsplit_once(" (").map_or(at, |(_, p)| p.trim_end_matches(')'));
        let (rest, _column) = place.rsplit_once(':')?;
        let (file, line) = rest.rsplit_once(':')?;
        Some((file.to_owned(), line.parse().ok()?))
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn frames_with_and_without_a_function_name() {
        let stack = "    at load (/home/u/init.js:12:5)\n    at <anonymous> (lunebar:/lunebar/boot.js:3:1)\n";
        assert_eq!(top_frame(stack), Some(("/home/u/init.js".into(), 12)));
        assert_eq!(top_frame("    at /home/u/a.js:7:1\n"), Some(("/home/u/a.js".into(), 7)));
        assert_eq!(top_frame(""), None);
    }
}
