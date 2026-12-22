// One request and one reply per connection, each a JSON object on one line:
// `{"command", "args", "options"}` and `{"ok", "result" | "error"}` (ipc.md, "Socket and protocol").
use serde::{Deserialize, Serialize};
use serde_json::{Map, Value as Json};

use crate::value::Value;

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Request {
    pub command: String,
    #[serde(default)]
    pub args: Vec<Json>,
    #[serde(default)]
    pub options: Map<String, Json>,
}

impl Request {
    /// `command` with `args` and no options.
    pub fn new(command: &str, args: Vec<Json>) -> Self {
        Self { command: command.into(), args, options: Map::new() }
    }

    pub fn parse(line: &str) -> Result<Self, String> {
        serde_json::from_str(line).map_err(|e| format!("not a request: {e}"))
    }

    pub fn to_line(&self) -> String {
        let mut line = serde_json::to_string(self).unwrap_or_default();
        line.push('\n');
        line
    }
}

/// What the bar answers: a result, or an error message.
pub type Reply = Result<Json, String>;

/// A `Reply` as it goes over the socket.
#[derive(Serialize, Deserialize)]
struct WireReply {
    ok: bool,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    result: Option<Json>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    error: Option<String>,
}

pub fn reply_line(reply: &Reply) -> String {
    let wire = match reply {
        Ok(result) => WireReply { ok: true, result: Some(result.clone()), error: None },
        Err(error) => WireReply { ok: false, result: None, error: Some(error.clone()) },
    };
    let mut line = serde_json::to_string(&wire).unwrap_or_default();
    line.push('\n');
    line
}

pub fn parse_reply(line: &str) -> Result<Reply, String> {
    let wire: WireReply = serde_json::from_str(line)
        .map_err(|_| format!("the bar sent a malformed reply: {}", line.trim()))?;
    Ok(match wire {
        WireReply { ok: true, result, .. } => Ok(result.unwrap_or(Json::Null)),
        WireReply { ok: false, error, .. } => Err(error.unwrap_or_else(|| "failed".to_owned())),
    })
}

pub fn to_json(value: &Value) -> Json {
    match value {
        Value::Null => Json::Null,
        Value::Bool(b) => Json::Bool(*b),
        Value::Int(i) => Json::from(*i),
        Value::Float(f) => serde_json::Number::from_f64(*f).map_or(Json::Null, Json::Number),
        Value::String(s) => Json::String(s.clone()),
        Value::Json(s) => serde_json::from_str(s).unwrap_or(Json::Null),
        Value::Array(items) => Json::Array(items.iter().map(to_json).collect()),
        Value::Object(fields) => {
            Json::Object(fields.iter().map(|(k, v)| (k.clone(), to_json(v))).collect())
        }
    }
}

pub fn from_json(json: &Json) -> Value {
    match json {
        Json::Null => Value::Null,
        Json::Bool(b) => Value::Bool(*b),
        Json::Number(n) => {
            n.as_i64().map_or_else(|| Value::Float(n.as_f64().unwrap_or(0.0)), Value::Int)
        }
        Json::String(s) => Value::String(s.clone()),
        Json::Array(items) => Value::Array(items.iter().map(from_json).collect()),
        Json::Object(fields) => {
            Value::Object(fields.iter().map(|(k, v)| (k.clone(), from_json(v))).collect())
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn requests_default_their_args_and_options() {
        let request = Request::parse(r#"{"command":"info"}"#).unwrap();
        assert_eq!(request, Request::new("info", vec![]));
        let request = Request::parse(r#"{"command":"call","args":["vpn",1]}"#).unwrap();
        assert_eq!(request.args, [json!("vpn"), json!(1)]);
    }

    #[test]
    fn malformed_requests_and_unknown_fields_are_errors() {
        assert!(Request::parse("info").is_err());
        assert!(Request::parse(r#"{"command":"info","extra":1}"#).is_err());
    }

    #[test]
    fn replies_round_trip() {
        for reply in [Ok(json!({"a": [1, "b"]})), Ok(Json::Null), Err("no such handler".to_owned())]
        {
            assert_eq!(parse_reply(&reply_line(&reply)), Ok(reply));
        }
        assert!(parse_reply("{}").is_err());
    }

    #[test]
    fn values_convert_both_ways() {
        let value = Value::object([
            ("n", Value::Int(3)),
            ("f", Value::Float(1.5)),
            ("list", Value::Array(vec![Value::Null, true.into(), "x".into()])),
        ]);
        assert_eq!(to_json(&value), json!({"n": 3, "f": 1.5, "list": [null, true, "x"]}));
        assert_eq!(from_json(&to_json(&value)), value);
        assert_eq!(to_json(&Value::Float(f64::NAN)), Json::Null);
    }
}
