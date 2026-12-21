// Generates Rust service `Table`s from `contract/services.json` into `$OUT_DIR/service_tables.rs`,
// so each service's fields, feeds, holds and item/record shapes come from one schema file.
use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::{env, fs};

use serde_json::{Map, Value};

pub fn generate(contract_dir: &Path) {
    let schema_path = contract_dir.join("services.json");
    println!("cargo:rerun-if-changed={}", schema_path.display());
    let text = fs::read_to_string(&schema_path).expect("contract/services.json reads");
    let root: Value = serde_json::from_str(&text).expect("contract/services.json parses");
    let services = root["services"].as_object().expect("services object");

    let mut code = String::from("// Generated from contract/services.json by build.rs.\n");
    code.push_str("use super::table::{Field, Kind, Shape, Table};\n\n");
    let mut all = Vec::new();
    for (name, spec) in services {
        let const_name = name.to_ascii_uppercase();
        emit_table(&mut code, &const_name, name, spec.as_object().expect("service object"));
        all.push(const_name);
    }
    writeln!(code, "pub static ALL: &[&Table] = &[").expect("write");
    for const_name in all {
        writeln!(code, "    &{const_name},").expect("write");
    }
    code.push_str("];\n");

    let out = PathBuf::from(env::var("OUT_DIR").expect("set by cargo")).join("service_tables.rs");
    fs::write(out, code).expect("OUT_DIR is writable");
}

fn emit_table(out: &mut String, const_name: &str, name: &str, spec: &Map<String, Value>) {
    let fields = spec["fields"].as_object().expect("fields object");
    writeln!(out, "pub static {const_name}: Table = Table {{").expect("write");
    writeln!(out, "    name: {name:?},").expect("write");
    writeln!(out, "    fields: &[").expect("write");
    for (fname, fspec) in fields {
        emit_field(out, fname, fspec.as_object().expect("field object"));
    }
    writeln!(out, "    ],").expect("write");
    emit_holds(out, spec.get("holds").and_then(Value::as_object));
    emit_shapes(out, spec, fields);
    writeln!(out, "}};\n").expect("write");
}

fn emit_field(out: &mut String, name: &str, spec: &Map<String, Value>) {
    let kind = match spec.get("kind").and_then(Value::as_str).unwrap_or("value") {
        "constant" => "Kind::Constant".to_owned(),
        "value" => "Kind::Value".to_owned(),
        "list" => "Kind::List".to_owned(),
        "item" => {
            let list = spec["list"].as_str().expect("item field has list");
            format!("Kind::Item({list:?})")
        }
        "record" => "Kind::Record".to_owned(),
        other => panic!("unknown field kind {other:?} on {name}"),
    };
    write!(out, "        Field::new({name:?}, {kind})").expect("write");
    if let Some(feed) = spec.get("feed").and_then(Value::as_str) {
        write!(out, ".feed({feed:?})").expect("write");
    }
    writeln!(out, ",").expect("write");
}

fn emit_holds(out: &mut String, holds: Option<&Map<String, Value>>) {
    let names: Vec<&str> =
        holds.map(|m| m.keys().map(String::as_str).collect()).unwrap_or_default();
    write!(out, "    holds: &[").expect("write");
    for (i, h) in names.iter().enumerate() {
        if i > 0 {
            out.push_str(", ");
        }
        write!(out, "{h:?}").expect("write");
    }
    writeln!(out, "],").expect("write");
}

fn emit_shapes(out: &mut String, spec: &Map<String, Value>, fields: &Map<String, Value>) {
    writeln!(out, "    shapes: &[").expect("write");
    for (fname, fspec) in fields {
        let kind = fspec.get("kind").and_then(Value::as_str).unwrap_or("value");
        let shape_fields = match kind {
            "list" => {
                let item = fspec["item"].as_str().expect("list field has item");
                spec["items"][item]["fields"].as_object().expect("item fields")
            }
            "record" => {
                let record = fspec["record"].as_str().expect("record field has record");
                spec["records"][record]["fields"].as_object().expect("record fields")
            }
            _ => continue,
        };
        emit_shape(out, fname, shape_fields);
    }
    writeln!(out, "    ],").expect("write");
}

fn emit_shape(out: &mut String, field: &str, shape_fields: &Map<String, Value>) {
    let mut required = Vec::new();
    let mut optional = Vec::new();
    for (k, v) in shape_fields {
        if v.get("optional").and_then(Value::as_bool).unwrap_or(false) {
            optional.push(k.as_str());
        } else {
            required.push(k.as_str());
        }
    }
    writeln!(
        out,
        "        Shape {{ field: {field:?}, required: &{required:?}, optional: &{optional:?} }},"
    )
    .expect("write");
}
