// Generates typed Rust host traits and registration wrappers from `contract/host.json` into
// `$OUT_DIR/host_bindings.rs`, replacing hand-written positional `Args` reads across `src/bridge/`
// and `src/app/host.rs`.
use std::collections::BTreeMap;
use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::{env, fs};

use serde_json::{Map, Value};

type GroupFuncs<'a> = Vec<(&'a str, &'a Map<String, Value>)>;

pub fn generate(contract_dir: &Path) {
    let schema_path = contract_dir.join("host.json");
    println!("cargo:rerun-if-changed={}", schema_path.display());
    let text = fs::read_to_string(&schema_path).expect("contract/host.json reads");
    let root: Value = serde_json::from_str(&text).expect("contract/host.json parses");
    let contract_version = root["contract_version"].as_str().expect("contract_version string");
    let functions = root["functions"].as_object().expect("functions object");

    let mut by_group: BTreeMap<&str, GroupFuncs<'_>> = BTreeMap::new();
    let mut engine_names = Vec::new();
    let mut all_names = Vec::new();
    for (name, spec) in functions {
        let spec = spec.as_object().expect("function object");
        let group = spec["group"].as_str().expect("group string");
        all_names.push(name.as_str());
        if group == "engine" {
            engine_names.push(name.as_str());
        } else {
            by_group.entry(group).or_default().push((name.as_str(), spec));
        }
    }

    let mut code = String::from("// Generated from contract/host.json by build.rs.\n");
    code.push_str("use crate::value::HostError;\n\n");
    code.push_str(
        "pub type HostFuture<T> = futures_util::future::LocalBoxFuture<'static, Result<T, HostError>>;\n\n",
    );
    writeln!(code, "pub const CONTRACT_VERSION: &str = {contract_version:?};").expect("write");
    writeln!(code, "pub const ENGINE_FUNCTIONS: &[&str] = &{engine_names:?};").expect("write");
    writeln!(code, "pub const ALL_NAMES: &[&str] = &{all_names:?};\n").expect("write");

    let mut app_code = String::from("// Generated from contract/host.json by build.rs.\n");
    for (group, funcs) in by_group {
        if group == "app" {
            emit_app_module(&mut app_code, &funcs);
        } else {
            emit_bridge_module(&mut code, group, &funcs);
        }
    }

    let out_dir = PathBuf::from(env::var("OUT_DIR").expect("set by cargo"));
    fs::write(out_dir.join("host_bindings.rs"), code).expect("OUT_DIR is writable");
    fs::write(out_dir.join("app_host_bindings.rs"), app_code).expect("OUT_DIR is writable");
}

fn emit_bridge_module(out: &mut String, group: &str, funcs: &[(&str, &Map<String, Value>)]) {
    writeln!(out, "pub mod {group} {{").expect("write");
    writeln!(out, "    #[allow(unused_imports)]").expect("write");
    writeln!(out, "    use std::rc::{{Rc, Weak}};").expect("write");
    writeln!(out, "    #[allow(unused_imports)]").expect("write");
    writeln!(out, "    use gtk::gio;").expect("write");
    writeln!(out, "    #[allow(unused_imports)]").expect("write");
    writeln!(out, "    use super::HostFuture;").expect("write");
    writeln!(out, "    #[allow(unused_imports)]").expect("write");
    writeln!(
        out,
        "    use crate::bridge::{{Bridge, Events, Handle, add, add_async, add_opening, add_subscription}};"
    )
    .expect("write");
    writeln!(out, "    #[allow(unused_imports)]").expect("write");
    writeln!(out, "    use crate::engine::Host;").expect("write");
    writeln!(out, "    #[allow(unused_imports)]").expect("write");
    writeln!(out, "    use crate::value::{{HostError, Value}};\n").expect("write");

    writeln!(out, "    #[allow(clippy::too_many_arguments)]").expect("write");
    writeln!(out, "    pub trait Handlers: 'static {{").expect("write");
    for &(name, spec) in funcs {
        emit_bridge_method_sig(out, name, spec);
    }
    writeln!(out, "    }}\n").expect("write");

    writeln!(
        out,
        "    pub fn register<H: Handlers>(host: &Host, weak: &Weak<Bridge>, handlers: Rc<H>) {{"
    )
    .expect("write");
    for &(name, spec) in funcs {
        emit_bridge_registration(out, name, spec);
    }
    writeln!(out, "    }}").expect("write");
    writeln!(out, "}}\n").expect("write");
}

fn emit_bridge_method_sig(out: &mut String, name: &str, spec: &Map<String, Value>) {
    let kind = spec["kind"].as_str().expect("kind");
    let args = spec["args"].as_array().expect("args");
    let mut params = vec!["&self".to_owned(), "b: &Rc<Bridge>".to_owned()];
    for arg in args {
        let aname = rust_ident(arg["name"].as_str().expect("arg name"));
        let atype = rust_type(arg["wire"].as_str().expect("wire type"));
        params.push(format!("{aname}: {atype}"));
    }
    let ret = match kind {
        "function" => "Result<Value, HostError>",
        "request" => {
            params.push("cancel: &gio::Cancellable".to_owned());
            "Result<HostFuture<Value>, HostError>"
        }
        "opening" => {
            params.push("events: Events".to_owned());
            params.push("cancel: &gio::Cancellable".to_owned());
            "Result<HostFuture<Handle>, HostError>"
        }
        "subscription" => {
            params.push("events: Events".to_owned());
            "Result<Handle, HostError>"
        }
        other => panic!("unknown kind {other:?}"),
    };
    writeln!(out, "        fn {name}({}) -> {ret};", params.join(", ")).expect("write");
}

fn emit_bridge_registration(out: &mut String, name: &str, spec: &Map<String, Value>) {
    let kind = spec["kind"].as_str().expect("kind");
    let args = spec["args"].as_array().expect("args");
    let args_pat = if args.is_empty() { "_" } else { "args" };
    writeln!(out, "        {{").expect("write");
    writeln!(out, "            let h = handlers.clone();").expect("write");
    let (adder, closure_sig, tail_args) = match kind {
        "function" => ("add", format!("move |b, {args_pat}|"), vec![]),
        "request" => ("add_async", format!("move |b, {args_pat}, cancel|"), vec!["cancel"]),
        "opening" => (
            "add_opening",
            format!("move |b, {args_pat}, events, cancel|"),
            vec!["events", "cancel"],
        ),
        "subscription" => {
            ("add_subscription", format!("move |b, {args_pat}, events|"), vec!["events"])
        }
        other => panic!("unknown kind {other:?}"),
    };
    writeln!(out, "            {adder}(host, weak, {name:?}, {closure_sig} {{").expect("write");
    let mut call_args = vec!["b".to_owned()];
    for (i, arg) in args.iter().enumerate() {
        let aname = rust_ident(arg["name"].as_str().expect("arg name"));
        let expr = parse_expr(arg["wire"].as_str().expect("wire type"), i);
        writeln!(out, "                let {aname} = {expr};").expect("write");
        call_args.push(aname);
    }
    for tail in tail_args {
        call_args.push(tail.to_owned());
    }
    writeln!(out, "                h.{name}({})", call_args.join(", ")).expect("write");
    writeln!(out, "            }});").expect("write");
    writeln!(out, "        }}").expect("write");
}

fn emit_app_module(out: &mut String, funcs: &[(&str, &Map<String, Value>)]) {
    writeln!(out, "mod bindings {{").expect("write");
    writeln!(out, "    #[allow(unused_imports)]").expect("write");
    writeln!(out, "    use std::rc::{{Rc, Weak}};").expect("write");
    writeln!(out, "    use super::super::{{App, Role, Runtime}};").expect("write");
    writeln!(out, "    #[allow(unused_imports)]").expect("write");
    writeln!(out, "    use crate::bridge::{{Bridge, Events, Handle, add, add_subscription}};")
        .expect("write");
    writeln!(out, "    use crate::engine::Host;").expect("write");
    writeln!(out, "    #[allow(unused_imports)]").expect("write");
    writeln!(out, "    use crate::value::{{HostError, Value}};\n").expect("write");

    writeln!(out, "    pub trait Handlers: 'static {{").expect("write");
    for &(name, spec) in funcs {
        let active_only = spec.get("active_only").and_then(Value::as_bool).unwrap_or(false);
        let kind = spec["kind"].as_str().expect("kind");
        let args = spec["args"].as_array().expect("args");
        let mut params = vec!["&self".to_owned(), "app: &Rc<App>".to_owned()];
        if !active_only {
            params.push("role: Role".to_owned());
        }
        params.push("runtime: &Rc<Runtime>".to_owned());
        for arg in args {
            let aname = rust_ident(arg["name"].as_str().expect("arg name"));
            let atype = rust_type(arg["wire"].as_str().expect("wire type"));
            params.push(format!("{aname}: {atype}"));
        }
        let ret = match kind {
            "function" => "Result<Value, HostError>",
            "subscription" => {
                params.push("events: Events".to_owned());
                "Result<Handle, HostError>"
            }
            other => panic!("unsupported app host kind {other:?} on {name}"),
        };
        writeln!(out, "        fn {name}({}) -> {ret};", params.join(", ")).expect("write");
    }
    writeln!(out, "    }}\n").expect("write");

    writeln!(
        out,
        "    pub fn register<H: Handlers>(host: &Host, bridge: &Weak<Bridge>, app: &Weak<App>, handlers: Rc<H>) {{"
    )
    .expect("write");
    for &(name, spec) in funcs {
        let active_only = spec.get("active_only").and_then(Value::as_bool).unwrap_or(false);
        let kind = spec["kind"].as_str().expect("kind");
        let args = spec["args"].as_array().expect("args");
        let args_pat = if args.is_empty() { "_" } else { "args" };
        writeln!(out, "        {{").expect("write");
        writeln!(out, "            let (app, h) = (app.clone(), handlers.clone());")
            .expect("write");
        if kind == "subscription" {
            writeln!(
                out,
                "            add_subscription(host, bridge, {name:?}, move |bridge, {args_pat}, events| {{"
            )
            .expect("write");
            writeln!(
                out,
                "                let app = app.upgrade().ok_or_else(|| HostError::failed(\"the app has shut down\"))?;"
            )
            .expect("write");
            if active_only {
                writeln!(
                    out,
                    "                let Some((Role::Active, runtime)) = app.role_of(bridge) else {{ return Err(HostError::failed(\"runtime is not active\")) }};"
                )
                .expect("write");
            } else {
                writeln!(
                    out,
                    "                let (role, runtime) = app.role_of(bridge).ok_or_else(|| HostError::failed(\"the runtime has shut down\"))?;"
                )
                .expect("write");
            }
            let mut call_args = vec!["&app".to_owned()];
            if !active_only {
                call_args.push("role".to_owned());
            }
            call_args.push("&runtime".to_owned());
            for (i, arg) in args.iter().enumerate() {
                let aname = rust_ident(arg["name"].as_str().expect("arg name"));
                let expr = parse_expr(arg["wire"].as_str().expect("wire type"), i);
                writeln!(out, "                let {aname} = {expr};").expect("write");
                call_args.push(aname);
            }
            call_args.push("events".to_owned());
            writeln!(out, "                h.{name}({})", call_args.join(", ")).expect("write");
            writeln!(out, "            }});").expect("write");
            writeln!(out, "        }}").expect("write");
            continue;
        }

        writeln!(out, "            add(host, bridge, {name:?}, move |bridge, {args_pat}| {{")
            .expect("write");
        writeln!(
            out,
            "                let Some(app) = app.upgrade() else {{ return Ok(Value::Null) }};"
        )
        .expect("write");
        if active_only {
            writeln!(
                out,
                "                let Some((Role::Active, runtime)) = app.role_of(bridge) else {{ return Ok(Value::Null) }};"
            )
            .expect("write");
        } else {
            writeln!(
                out,
                "                let Some((role, runtime)) = app.role_of(bridge) else {{ return Ok(Value::Null) }};"
            )
            .expect("write");
        }
        let mut call_args = vec!["&app".to_owned()];
        if !active_only {
            call_args.push("role".to_owned());
        }
        call_args.push("&runtime".to_owned());
        for (i, arg) in args.iter().enumerate() {
            let aname = rust_ident(arg["name"].as_str().expect("arg name"));
            let expr = parse_expr(arg["wire"].as_str().expect("wire type"), i);
            writeln!(out, "                let {aname} = {expr};").expect("write");
            call_args.push(aname);
        }
        writeln!(out, "                h.{name}({})", call_args.join(", ")).expect("write");
        writeln!(out, "            }});").expect("write");
        writeln!(out, "        }}").expect("write");
    }
    writeln!(out, "    }}").expect("write");
    writeln!(out, "}}\n").expect("write");
}

fn rust_ident(name: &str) -> String {
    match name {
        "type" | "match" | "in" | "ref" | "mod" | "move" | "fn" | "let" => format!("r#{name}"),
        _ => name.to_owned(),
    }
}

fn rust_type(kind: &str) -> &'static str {
    match kind {
        "u32" => "u32",
        "opt_u32" => "Option<u32>",
        "i64" => "i64",
        "f64" => "f64",
        "bool" => "bool",
        "opt_bool" => "Option<bool>",
        "string" => "String",
        "opt_string" => "Option<String>",
        "strings" => "Vec<String>",
        "string_map" => "Vec<(String, String)>",
        "list" | "rest" => "&[Value]",
        "value" => "&Value",
        other => panic!("unknown wire arg type {other:?}"),
    }
}

fn parse_expr(kind: &str, index: usize) -> String {
    match kind {
        "u32" => format!("args.u32({index})?"),
        "opt_u32" => format!("args.opt_u32({index})?"),
        "i64" => format!("args.i64({index})?"),
        "f64" => format!("args.f64({index})?"),
        "bool" => format!("args.bool({index})?"),
        "opt_bool" => format!("args.opt_bool({index})?"),
        "string" => format!("args.string({index})?"),
        "opt_string" => format!("args.opt_string({index})?"),
        "strings" => format!("args.strings({index})?"),
        "string_map" => format!("args.string_map({index})?"),
        "list" => format!("args.list({index})?"),
        "value" => format!("args.get({index})"),
        "rest" => format!("args.rest({index})"),
        other => panic!("unknown wire arg type {other:?}"),
    }
}
