// Plain values: all that crosses between Rust and JS (host.md, "Values").
use std::fmt;

#[derive(Clone, Debug, PartialEq, Default)]
pub enum Value {
    /// `null` and `undefined`.
    #[default]
    Null,
    Bool(bool),
    Int(i64),
    Float(f64),
    String(String),
    /// Pre-serialized JSON text that the JS engine parses directly into a JS value.
    Json(String),
    Array(Vec<Value>),
    /// A plain object, keys in insertion order.
    Object(Vec<(String, Value)>),
}

impl Value {
    pub fn object<K: Into<String>>(fields: impl IntoIterator<Item = (K, Value)>) -> Self {
        Value::Object(fields.into_iter().map(|(k, v)| (k.into(), v)).collect())
    }

    pub fn as_str(&self) -> Option<&str> {
        match self {
            Value::String(s) => Some(s),
            _ => None,
        }
    }

    pub fn as_f64(&self) -> Option<f64> {
        match self {
            Value::Int(i) => Some(*i as f64),
            Value::Float(f) => Some(*f),
            _ => None,
        }
    }

    /// A whole number, from an integer or an integral float (JS has one number type).
    pub fn as_i64(&self) -> Option<i64> {
        match self {
            Value::Int(i) => Some(*i),
            // In range only: `as` would saturate 1e20 to i64::MAX.
            Value::Float(f)
                if f.fract() == 0.0 && (-(2f64.powi(63))..2f64.powi(63)).contains(f) =>
            {
                Some(*f as i64)
            }
            _ => None,
        }
    }

    pub fn as_bool(&self) -> Option<bool> {
        match self {
            Value::Bool(b) => Some(*b),
            _ => None,
        }
    }

    pub fn is_null(&self) -> bool {
        matches!(self, Value::Null)
    }

    /// A field of an object; `Null` when absent or not an object.
    pub fn get(&self, key: &str) -> &Value {
        const NULL: Value = Value::Null;
        match self {
            Value::Object(fields) => {
                fields.iter().find(|(k, _)| k == key).map_or(&NULL, |(_, v)| v)
            }
            _ => &NULL,
        }
    }

    /// An array's items; none for anything else.
    pub fn items(&self) -> &[Value] {
        match self {
            Value::Array(items) => items,
            _ => &[],
        }
    }

    /// The field `key` as a string; `None` when missing or not a string.
    pub fn string(&self, key: &str) -> Option<String> {
        self.get(key).as_str().map(str::to_owned)
    }

    /// The field `key`'s strings, other items left out.
    pub fn strings(&self, key: &str) -> Vec<String> {
        self.get(key).items().iter().filter_map(Value::as_str).map(str::to_owned).collect()
    }

    /// The one of `names` the string field `key` is, else `default`.
    pub fn known(&self, key: &str, names: &[&'static str], default: &'static str) -> &'static str {
        let given = self.get(key).as_str();
        given.and_then(|g| names.iter().find(|n| **n == g)).copied().unwrap_or(default)
    }

    /// An object's string fields as pairs, other fields left out; `None` for a non-object.
    pub fn string_pairs(&self) -> Option<Vec<(String, String)>> {
        let Value::Object(fields) = self else { return None };
        Some(fields.iter().filter_map(|(k, v)| Some((k.clone(), v.as_str()?.to_owned()))).collect())
    }

    /// What kind of value it is, for error messages.
    pub fn kind(&self) -> &'static str {
        match self {
            Value::Null => "null",
            Value::Bool(_) => "a boolean",
            Value::Int(_) | Value::Float(_) => "a number",
            Value::String(_) => "a string",
            Value::Json(_) => "a JSON value",
            Value::Array(_) => "an array",
            Value::Object(_) => "an object",
        }
    }
}

impl From<bool> for Value {
    fn from(b: bool) -> Self {
        Value::Bool(b)
    }
}

impl From<i32> for Value {
    fn from(i: i32) -> Self {
        Value::Int(i.into())
    }
}

impl From<u32> for Value {
    fn from(i: u32) -> Self {
        Value::Int(i.into())
    }
}

impl From<i64> for Value {
    fn from(i: i64) -> Self {
        Value::Int(i)
    }
}

impl From<f64> for Value {
    fn from(f: f64) -> Self {
        Value::Float(f)
    }
}

impl From<&str> for Value {
    fn from(s: &str) -> Self {
        Value::String(s.to_owned())
    }
}

impl From<String> for Value {
    fn from(s: String) -> Self {
        Value::String(s)
    }
}

impl<T: Into<Value>> From<Option<T>> for Value {
    fn from(v: Option<T>) -> Self {
        v.map_or(Value::Null, Into::into)
    }
}

impl<T: Into<Value>> From<Vec<T>> for Value {
    fn from(v: Vec<T>) -> Self {
        Value::Array(v.into_iter().map(Into::into).collect())
    }
}

/// A host function's arguments, with typed accessors that fail with a message naming the position.
pub struct Args(pub Vec<Value>);

impl Args {
    pub fn get(&self, i: usize) -> &Value {
        const NULL: Value = Value::Null;
        self.0.get(i).unwrap_or(&NULL)
    }

    /// Takes the last argument off, as a whole number: a token or callback id the JS layer adds
    /// after a host function's own arguments.
    pub fn pop_u32(&mut self) -> Result<u32, HostError> {
        let last = self.u32(self.0.len().saturating_sub(1))?;
        self.0.pop();
        Ok(last)
    }

    pub fn string(&self, i: usize) -> Result<String, HostError> {
        self.get(i).as_str().map(str::to_owned).ok_or_else(|| self.wrong(i, "a string"))
    }

    pub fn opt_string(&self, i: usize) -> Result<Option<String>, HostError> {
        match self.get(i) {
            Value::Null => Ok(None),
            v => v
                .as_str()
                .map(|s| Some(s.to_owned()))
                .ok_or_else(|| self.wrong(i, "a string or null")),
        }
    }

    pub fn u32(&self, i: usize) -> Result<u32, HostError> {
        let v = self.get(i).as_i64().and_then(|n| u32::try_from(n).ok());
        v.ok_or_else(|| self.wrong(i, "a whole number"))
    }

    pub fn opt_u32(&self, i: usize) -> Result<Option<u32>, HostError> {
        match self.get(i) {
            Value::Null => Ok(None),
            _ => self.u32(i).map(Some),
        }
    }

    pub fn i64(&self, i: usize) -> Result<i64, HostError> {
        self.get(i).as_i64().ok_or_else(|| self.wrong(i, "a whole number"))
    }

    pub fn f64(&self, i: usize) -> Result<f64, HostError> {
        self.get(i).as_f64().ok_or_else(|| self.wrong(i, "a number"))
    }

    pub fn bool(&self, i: usize) -> Result<bool, HostError> {
        self.get(i).as_bool().ok_or_else(|| self.wrong(i, "true or false"))
    }

    pub fn opt_bool(&self, i: usize) -> Result<Option<bool>, HostError> {
        match self.get(i) {
            Value::Null => Ok(None),
            _ => self.bool(i).map(Some),
        }
    }

    /// The arguments from index `start` onward; empty when fewer were passed.
    pub fn rest(&self, start: usize) -> &[Value] {
        self.0.get(start..).unwrap_or(&[])
    }

    pub fn strings(&self, i: usize) -> Result<Vec<String>, HostError> {
        let Value::Array(items) = self.get(i) else {
            return Err(self.wrong(i, "a list of strings"));
        };
        let strings = items.iter().map(|v| v.as_str().map(str::to_owned));
        strings.collect::<Option<_>>().ok_or_else(|| self.wrong(i, "a list of strings"))
    }

    pub fn list(&self, i: usize) -> Result<&[Value], HostError> {
        match self.get(i) {
            Value::Array(items) => Ok(items),
            _ => Err(self.wrong(i, "a list")),
        }
    }

    /// An object's string fields as pairs; other fields are left out.
    pub fn string_map(&self, i: usize) -> Result<Vec<(String, String)>, HostError> {
        self.get(i).string_pairs().ok_or_else(|| self.wrong(i, "an object"))
    }

    fn wrong(&self, i: usize, expected: &str) -> HostError {
        HostError::invalid(format!(
            "argument {}: expected {expected}, got {}",
            i + 1,
            self.get(i).kind()
        ))
    }
}

/// How a host call failed; the JS layer sees the kind as the error's `name`.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ErrorKind {
    /// The JS layer passed something wrong: a bug in Lunebar's own JS.
    Invalid,
    /// The config used an API wrongly; the message names what (`compositor: toggle_overview
    /// needs caps.overview`), so it reaches the config as it is.
    Usage,
    /// An operation failed: I/O, a daemon, a parse.
    Failed,
    /// The call's owner went first.
    Cancelled,
    /// A `pick` program failed to compile or run.
    Pick,
}

#[derive(Clone, Debug, PartialEq)]
pub struct HostError {
    pub kind: ErrorKind,
    pub message: String,
    /// A short text to show (api.md, "Errors"); the message, capitalised, when `None`.
    reason: Option<String>,
}

impl HostError {
    fn new(kind: ErrorKind, message: impl Into<String>) -> Self {
        Self { kind, message: message.into(), reason: None }
    }

    pub fn invalid(message: impl Into<String>) -> Self {
        Self::new(ErrorKind::Invalid, message)
    }

    pub fn usage(message: impl Into<String>) -> Self {
        Self::new(ErrorKind::Usage, message)
    }

    pub fn is_invalid(&self) -> bool {
        self.kind == ErrorKind::Invalid
    }

    /// Shows `reason`, capitalised, in place of the message (api.md, "Errors").
    pub fn with_reason(self, reason: &str) -> Self {
        Self { reason: Some(capitalised(reason)), ..self }
    }

    pub fn failed(message: impl Into<String>) -> Self {
        Self::new(ErrorKind::Failed, message)
    }

    pub fn cancelled() -> Self {
        Self::new(ErrorKind::Cancelled, "cancelled")
    }

    pub fn pick(message: impl Into<String>) -> Self {
        Self::new(ErrorKind::Pick, message)
    }

    /// As thrown by the host function `function`: a wrong argument names the function it was
    /// passed to; other errors say what failed themselves.
    pub fn in_function(self, function: &str) -> Self {
        match self.kind {
            ErrorKind::Invalid => Self::invalid(format!("{function}: {}", self.message)),
            _ => self,
        }
    }

    /// The JS `name` of errors of this kind.
    pub fn name(&self) -> &'static str {
        match self.kind {
            ErrorKind::Invalid | ErrorKind::Usage => "TypeError",
            ErrorKind::Failed => "Error",
            ErrorKind::Cancelled => "AbortError",
            ErrorKind::Pick => "PickError",
        }
    }

    /// As the `err` payload of an async call: `{ name, message, reason }`.
    pub fn to_value(&self) -> Value {
        let reason = self.reason.clone().unwrap_or_else(|| capitalised(&self.message));
        Value::object([
            ("name", self.name().into()),
            ("message", self.message.clone().into()),
            ("reason", reason.into()),
        ])
    }
}

fn capitalised(text: &str) -> String {
    let mut chars = text.chars();
    chars.next().map_or_else(String::new, |first| first.to_uppercase().chain(chars).collect())
}

impl fmt::Display for HostError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.message)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn integral_floats_are_whole_numbers() {
        assert_eq!(Value::Float(3.0).as_i64(), Some(3));
        assert_eq!(Value::Float(3.5).as_i64(), None);
        assert_eq!(Value::Float(1e20).as_i64(), None, "out of range, not saturated");
        assert_eq!(Value::Float(f64::NAN).as_i64(), None);
    }

    #[test]
    fn wrong_arguments_name_their_position() {
        let args = Args(vec![Value::Int(1)]);
        assert_eq!(
            args.string(0).unwrap_err().message,
            "argument 1: expected a string, got a number"
        );
        assert_eq!(
            args.u32(1).unwrap_err().message,
            "argument 2: expected a whole number, got null"
        );
    }

    #[test]
    fn trailing_ids_come_off_the_end() {
        let mut args = Args(vec!["a".into(), Value::Int(7), Value::Int(9)]);
        assert_eq!((args.pop_u32(), args.pop_u32()), (Ok(9), Ok(7)));
        assert_eq!(args.0, ["a".into()]);
        assert!(args.pop_u32().is_err());
        assert_eq!(args.0.len(), 1, "a wrong one stays");
    }

    #[test]
    fn only_wrong_arguments_name_the_function() {
        let wrong = HostError::invalid("argument 1: expected a string, got null");
        assert_eq!(
            wrong.in_function("http").message,
            "http: argument 1: expected a string, got null"
        );
        assert_eq!(HostError::failed("refused").in_function("http").message, "refused");
    }

    #[test]
    fn failures_carry_a_short_reason() {
        let action = HostError::failed("join: secrets were required").with_reason("secrets");
        assert_eq!(action.to_value().string("reason").unwrap(), "Secrets");
        let other = HostError::failed("connection refused").to_value();
        assert_eq!(other.string("reason").unwrap(), "Connection refused");
        assert_eq!(HostError::cancelled().to_value().string("reason").unwrap(), "Cancelled");
    }

    #[test]
    fn reading_plain_objects() {
        let list = Value::Array(vec!["a".into(), Value::Int(1)]);
        let v = Value::object([("s", "x".into()), ("l", list), ("k", "b".into())]);
        assert_eq!(v.string("s").as_deref(), Some("x"));
        assert_eq!(v.string("l"), None, "not a string");
        assert_eq!(v.strings("l"), ["a"]);
        assert_eq!(v.get("l").items().len(), 2);
        assert!(v.get("s").items().is_empty());
        assert_eq!(v.known("k", &["a", "b"], "a"), "b");
        assert_eq!(v.known("s", &["a", "b"], "a"), "a", "unknown names fall back");
    }

    #[test]
    fn lists_and_string_maps() {
        let map = Value::object([("a", "x".into()), ("n", Value::Int(1))]);
        let args = Args(vec![Value::Array(vec![Value::Int(1)]), map]);
        assert_eq!(args.list(0).expect("a list"), [Value::Int(1)]);
        assert_eq!(args.string_map(1).expect("an object"), [("a".to_owned(), "x".to_owned())]);
        assert!(args.list(1).unwrap_err().message.contains("expected a list"));
        assert!(args.string_map(0).unwrap_err().message.contains("expected an object"));
    }

    #[test]
    fn fields_of_objects() {
        let v = Value::object([("a", Value::Int(1))]);
        assert_eq!(v.get("a"), &Value::Int(1));
        assert!(v.get("b").is_null());
    }

    #[test]
    fn optional_and_rest_arguments() {
        let args = Args(vec![Value::Int(7), Value::Null, Value::Bool(true), "x".into()]);
        assert_eq!(args.opt_u32(0), Ok(Some(7)));
        assert_eq!(args.opt_u32(1), Ok(None));
        assert_eq!(args.opt_u32(9), Ok(None));
        assert!(args.opt_u32(3).is_err());
        assert_eq!(args.opt_bool(1), Ok(None));
        assert_eq!(args.opt_bool(2), Ok(Some(true)));
        assert!(args.opt_bool(0).is_err());
        assert_eq!(args.rest(2), &[Value::Bool(true), "x".into()]);
        assert!(args.rest(9).is_empty());
    }
}
