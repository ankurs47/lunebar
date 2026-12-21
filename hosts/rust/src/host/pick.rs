// `pick` (api.md, "Reducing large results"): a jq program, run by jaq on a pool thread, that
// reduces a large JSON payload so only the small result reaches JS. A caller already in a pool
// job (after its I/O) runs `apply`; others `apply_on_pool`.
use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use jaq_core::load::{Arena, File, Loader};
use jaq_core::{Compiler, Ctx, Native, Vars, compile, data, unwrap_valr};
use jaq_json::{Val, read};

use crate::value::HostError;

type Filter = compile::Filter<Native<data::JustLut<Val>>>;

// Compiled programs are kept per pool thread, keyed by their text: compiling jaq's standard
// library each time would dominate small payloads, and a filter is not `Send`. Past `CACHED`
// programs (a config building them on the fly) the cache starts over.
const CACHED: usize = 256;

thread_local! {
    static COMPILED: RefCell<HashMap<String, Rc<Filter>>> = RefCell::new(HashMap::new());
}

/// `json` reduced by `program`, serialized as JSON. The program must produce exactly one value.
pub fn apply(program: &str, json: &[u8]) -> Result<String, HostError> {
    let filter = compiled(program)?;
    let input = read::parse_single(json).map_err(|e| HostError::pick(format!("not JSON: {e}")))?;
    let ctx = Ctx::<data::JustLut<Val>>::new(&filter.lut, Vars::new([]));
    let mut outputs = filter.id.run((ctx, input)).map(unwrap_valr);
    let first = outputs.next().ok_or_else(|| HostError::pick(single("no output")))?;
    let first = first.map_err(run_error)?;
    match outputs.next() {
        None => Ok(first.to_string()),
        Some(Err(e)) => Err(run_error(e)),
        Some(Ok(_)) => Err(HostError::pick(single("more than one output"))),
    }
}

/// `apply` in a pool job.
pub async fn apply_on_pool(
    program: String,
    json: impl AsRef<[u8]> + Send + 'static,
) -> Result<String, HostError> {
    let reduced = crate::platform::io::pool::run(move || apply(&program, json.as_ref())).await;
    reduced.map_err(|e| HostError::failed(format!("pick failed: {e}")))?
}

// jq's `error("bad")` says `bad`, not the JSON string `"bad"`.
fn run_error(e: jaq_core::Error<Val>) -> HostError {
    match e.into_val() {
        Val::TStr(text) => HostError::pick(String::from_utf8_lossy(&text).into_owned()),
        other => HostError::pick(other.to_string()),
    }
}

fn single(what: &str) -> String {
    format!("the program produced {what}; wrap it in [ ] to collect a stream")
}

fn compiled(program: &str) -> Result<Rc<Filter>, HostError> {
    if let Some(filter) = COMPILED.with(|c| c.borrow().get(program).cloned()) {
        return Ok(filter);
    }
    let filter = Rc::new(compile_program(program)?);
    COMPILED.with(|c| {
        let mut cache = c.borrow_mut();
        if cache.len() >= CACHED {
            cache.clear();
        }
        cache.insert(program.to_owned(), filter.clone());
    });
    Ok(filter)
}

fn compile_program(code: &str) -> Result<Filter, HostError> {
    let defs = jaq_core::defs().chain(jaq_std::defs()).chain(jaq_json::defs());
    let funs = jaq_core::funs().chain(jaq_std::funs()).chain(jaq_json::funs());
    let arena = Arena::default();
    let modules = Loader::new(defs).load(&arena, File { code, path: () }).map_err(|errors| {
        let messages = errors.into_iter().flat_map(|(_, e)| load_messages(e));
        HostError::pick(format!("syntax error: {}", messages.collect::<Vec<_>>().join("; ")))
    })?;
    Compiler::default().with_funs(funs).compile(modules).map_err(|errors| {
        let undefined = errors
            .into_iter()
            .flat_map(|(_, es)| es)
            .map(|(name, kind)| format!("undefined {} {name}", kind.as_str()));
        HostError::pick(undefined.collect::<Vec<_>>().join("; "))
    })
}

fn load_messages(e: jaq_core::load::Error<&str>) -> Vec<String> {
    use jaq_core::load::Error;
    match e {
        Error::Io(errors) => errors.into_iter().map(|(path, e)| format!("{path}: {e}")).collect(),
        Error::Lex(errors) => {
            errors.into_iter().map(|(expect, at)| expected(expect.as_str(), at)).collect()
        }
        Error::Parse(errors) => {
            errors.into_iter().map(|(expect, at)| expected(expect.as_str(), at)).collect()
        }
    }
}

fn expected(what: &str, at: &str) -> String {
    let near: String = at.chars().take(20).collect();
    if near.is_empty() {
        format!("expected {what} at the end")
    } else {
        format!("expected {what} at '{near}'")
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_stray_invalid_byte_in_a_string_still_parses() {
        // The pick gets the body's bytes as they came, as it did the lossily decoded text.
        let body = b"{\"name\":\"calf\xe9\"}";
        let picked = apply(".name", body).expect("bytes that aren't UTF-8 are tolerated");
        assert!(picked.starts_with('"') && picked.contains("calf"), "{picked}");
    }

    #[test]
    fn reduces_to_one_value_as_json() {
        let rows = br#"[{"id":1,"name":"a","extra":true},{"id":2,"name":"b"}]"#;
        assert_eq!(
            apply("[.[] | {id, name}]", rows).unwrap(),
            r#"[{"id":1,"name":"a"},{"id":2,"name":"b"}]"#
        );
        assert_eq!(apply(".n + 1", br#"{"n":41}"#).unwrap(), "42");
    }

    #[test]
    fn errors_say_what_went_wrong() {
        assert!(apply("[.[] | ", b"[]").unwrap_err().message.starts_with("syntax error: expected"));
        assert_eq!(apply(r#"error("bad")"#, b"{}").unwrap_err().message, "bad");
        assert!(apply(".[]", b"[1,2]").unwrap_err().message.contains("wrap it in [ ]"));
        assert!(apply(".", b"nope").unwrap_err().message.starts_with("not JSON"));
        assert!(apply("nosuch", b"1").unwrap_err().message.contains("undefined"));
    }
}
