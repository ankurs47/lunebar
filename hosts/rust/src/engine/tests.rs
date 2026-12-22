// The engine through `JsEngine`, so another engine can be checked by the same tests.
use std::cell::RefCell;
use std::rc::Rc;

use super::*;

static FILES: &[(&str, &str)] = &[
    (
        "t/main.js",
        "import { twice } from './lib.js';\n\
         __host.set_dispatch((id, kind, payload) => __host.record(`${id}:${kind}:${JSON.stringify(payload)}`));\n\
         __host.record(String(twice(21)));\n\
         Promise.resolve().then(() => __host.record('job'));\n",
    ),
    ("t/lib.js", "export const twice = (x) => x * 2;\n"),
    ("t/throws.js", "\n\nthrow new RangeError('bad');\n"),
    (
        "t/reenter.js",
        "__host.set_dispatch((id) => __host.record(`cb ${id}`));\n__host.emit(7);\n__host.record('after');\n",
    ),
    (
        "t/reject.js",
        "Promise.reject(new Error('lost'));\nconst caught = Promise.reject(new Error('kept'));\ncaught.catch(() => {});\n",
    ),
    (
        "t/reject_getter.js",
        "Promise.reject({ get message() { Promise.reject(new Error('inner')); return 'outer'; } });\n",
    ),
    ("t/spin.js", "__host.set_dispatch(() => { for (;;) {} });\n"),
    (
        "t/values.js",
        "__host.record(JSON.stringify(__host.echo({ a: [1, 2.5, 'x', null, true] })));\n",
    ),
    (
        "t/json.js",
        "const v = __host.json('{\"a\":[1,\"x\"],\"b\":true}');\n\
         __host.record(`${typeof v}:${v.a[0]}:${v.a[1]}:${v.b}`);\n",
    ),
    (
        "t/cycle.js",
        "const a = {}; a.self = a;\n\
         try { __host.echo(a); } catch (e) { __host.record(`${e.name}: ${e.message}`); }\n",
    ),
];

struct Fixture {
    host: Rc<Host>,
    engine: Engine,
    records: Rc<RefCell<Vec<String>>>,
    uncaught: Rc<RefCell<Vec<(Uncaught, JsError)>>>,
}

fn fixture() -> Fixture {
    let uncaught = Rc::new(RefCell::new(Vec::new()));
    let sink = uncaught.clone();
    let host = Rc::new(Host::new(ModuleLoader::new(FILES), move |what, e| {
        sink.borrow_mut().push((what, e))
    }));
    let records = Rc::new(RefCell::new(Vec::new()));
    let r = records.clone();
    host.add("record", move |args| {
        r.borrow_mut().push(args.string(0)?);
        Ok(Value::Null)
    });
    host.add("echo", |args| Ok(args.get(0).clone()));
    host.add("json", |args| Ok(Value::Json(args.string(0)?)));
    let weak = Rc::downgrade(&host);
    // Like a GTK signal during a host call: delivered while JS runs, so it's queued.
    host.add("emit", move |args| {
        let host = weak.upgrade().expect("alive");
        assert!(host.is_running());
        host.queue(Delivery::new(args.u32(0)?, "event", Value::Null));
        Ok(Value::Null)
    });
    let engine = Engine::new(host.clone()).expect("an engine");
    Fixture { host, engine, records, uncaught }
}

#[test]
fn imports_run_modules_and_their_jobs() {
    let f = fixture();
    f.engine.import("lunebar:/t/main.js").unwrap();
    assert_eq!(*f.records.borrow(), ["42", "job"]);
}

#[test]
fn dispatch_calls_the_saved_function_with_plain_values() {
    let f = fixture();
    f.engine.import("lunebar:/t/main.js").unwrap();
    f.engine.dispatch(Delivery::new(3, "ok", Value::object([("n", Value::Int(1))])));
    assert_eq!(f.records.borrow().last().unwrap(), r#"3:ok:{"n":1}"#);
}

#[test]
fn a_module_that_throws_is_an_error_at_its_line() {
    let f = fixture();
    let e = f.engine.import("lunebar:/t/throws.js").unwrap_err();
    assert_eq!((e.name.as_str(), e.message.as_str()), ("RangeError", "bad"));
    assert_eq!((e.file.as_deref(), e.line), (Some("lunebar:/t/throws.js"), 3));
    assert!(
        f.uncaught.borrow().is_empty(),
        "reported once, as the error, not again as a rejection"
    );
}

#[test]
fn deliveries_during_a_host_call_run_before_it_returns() {
    let f = fixture();
    f.engine.import("lunebar:/t/reenter.js").unwrap();
    assert_eq!(*f.records.borrow(), ["cb 7", "after"]);
    assert!(!f.host.is_running());
}

#[test]
fn only_rejections_left_unhandled_are_reported() {
    let f = fixture();
    f.engine.import("lunebar:/t/reject.js").unwrap();
    let uncaught = f.uncaught.borrow();
    assert_eq!(uncaught.len(), 1, "{uncaught:?}");
    assert_eq!((uncaught[0].0, uncaught[0].1.message.as_str()), (Uncaught::Rejection, "lost"));
}

#[test]
fn a_reason_that_rejects_another_promise_is_no_borrow_panic() {
    let f = fixture();
    f.engine.import("lunebar:/t/reject_getter.js").unwrap();
    assert_eq!(f.uncaught.borrow().len(), 2, "neither rejection is dropped");
}

#[test]
fn values_round_trip() {
    let f = fixture();
    f.engine.import("lunebar:/t/values.js").unwrap();
    assert_eq!(f.records.borrow()[0], r#"{"a":[1,2.5,"x",null,true]}"#);
}

#[test]
fn json_values_are_parsed_by_the_engine() {
    let f = fixture();
    f.engine.import("lunebar:/t/json.js").unwrap();
    assert_eq!(f.records.borrow()[0], "object:1:x:true");
}

#[test]
fn a_cyclic_value_is_a_type_error_not_a_stack_overflow() {
    let f = fixture();
    f.engine.import("lunebar:/t/cycle.js").unwrap();
    let record = &f.records.borrow()[0];
    assert!(record.starts_with("TypeError: echo: a value nested more than"), "{record}");
}

#[test]
#[ignore = "takes ENTRY_LIMIT (5 s)"]
fn a_runaway_callback_is_interrupted() {
    let f = fixture();
    f.engine.import("lunebar:/t/spin.js").unwrap();
    f.engine.dispatch(Delivery::new(1, "event", Value::Null));
    assert_eq!(f.uncaught.borrow()[0].0, Uncaught::Callback);
}

#[test]
fn unknown_modules_fail_to_import() {
    let f = fixture();
    let e = f.engine.import("lunebar:/t/missing.js").unwrap_err();
    assert!(e.message.contains("no built-in module"), "{e}");
}
