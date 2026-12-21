use super::*;
use gtk::glib::variant::ToVariant;
use serde_json::json;

fn ty(signature: &str) -> &VariantTy {
    VariantTy::new(signature).unwrap()
}

fn round_trip(value: Json, signature: &str) -> Json {
    let variant = from_json(&value, ty(signature)).unwrap();
    assert_eq!(variant.type_().as_str(), signature);
    to_json(&variant)
}

#[test]
fn values_go_to_json() {
    let dict = std::collections::HashMap::from([("a", 1u32.to_variant())]).to_variant();
    assert_eq!(dict.type_().as_str(), "a{sv}");
    assert_eq!(to_json(&dict), json!({ "a": 1 }));
    assert_eq!(to_json(&(true, 2.5f64, "s").to_variant()), json!([true, 2.5, "s"]));
    assert_eq!(to_json(&u64::MAX.to_variant()), json!(u64::MAX));
    let path = ObjectPath::try_from("/a/b".to_owned()).unwrap();
    assert_eq!(to_json(&Variant::from(path)), json!("/a/b"));
}

#[test]
fn json_takes_the_type_asked_for() {
    assert_eq!(round_trip(json!(7), "y"), json!(7));
    assert_eq!(round_trip(json!(-3), "x"), json!(-3));
    assert_eq!(round_trip(json!(2), "d"), json!(2.0));
    assert_eq!(round_trip(json!("/o"), "o"), json!("/o"));
    assert_eq!(round_trip(json!({ "1": "a" }), "a{us}"), json!({ "1": "a" }));
    assert_eq!(round_trip(json!(["a", [1, 2]]), "(sai)"), json!(["a", [1, 2]]));
    assert_eq!(round_trip(json!(null), "ms"), json!(null));
    assert_eq!(round_trip(json!({ "k": [1, "x"] }), "a{sv}"), json!({ "k": [1, "x"] }));
}

#[test]
fn a_variant_takes_the_type_json_has() {
    let guessed = |value: Json| {
        let variant = from_json(&value, VariantTy::VARIANT).unwrap();
        variant.as_variant().unwrap().type_().as_str().to_owned()
    };
    assert_eq!(guessed(json!(1)), "i");
    assert_eq!(guessed(json!(1u64 << 40)), "x");
    assert_eq!(guessed(json!(0.5)), "d");
    assert_eq!(guessed(json!({ "a": true })), "a{sv}");
}

#[test]
fn what_doesnt_fit_is_an_error() {
    assert_eq!(from_json(&json!(300), ty("y")).unwrap_err(), "300 doesn't fit D-Bus type y");
    assert_eq!(from_json(&json!("x"), ty("u")).unwrap_err(), "\"x\" doesn't fit D-Bus type u");
    assert_eq!(from_json(&json!("rel"), ty("o")).unwrap_err(), "\"rel\" doesn't fit D-Bus type o");
    assert_eq!(from_json(&json!([1]), ty("(ii)")).unwrap_err(), "[1] doesn't have 2 items");
    assert!(from_json(&json!(null), VariantTy::VARIANT).is_err());
}

#[test]
fn indefinite_types_are_an_error() {
    for signature in ["*", "?", "a*", "(i*)", "m?"] {
        assert!(from_json(&json!([1]), ty(signature)).is_err(), "{signature}");
    }
}

#[test]
fn arguments_and_results_are_tuples() {
    let args = arguments(&[json!(1), json!("a")], &["u".into(), "s".into()]).unwrap();
    assert_eq!(args.type_().as_str(), "(us)");
    assert_eq!(results(&args), vec![json!(1), json!("a")]);
    let short = arguments(&[json!(1)], &["u".into(), "s".into()]).unwrap_err();
    assert_eq!(short, "takes 2 arguments, not 1");
    assert_eq!(arguments(&[json!(1)], &[]).unwrap_err(), "takes 0 arguments, not 1");
}
