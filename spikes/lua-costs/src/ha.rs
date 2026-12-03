use mlua::{Function, Lua, LuaSerdeExt, Value};
use serde_json::json;
use std::hint::black_box;
use std::time::Instant;

fn state(id: &str, s: &str) -> serde_json::Value {
    json!({"entity_id": id, "state": s,
      "attributes": {"state_class": "measurement", "unit_of_measurement": "W", "device_class": "power",
                     "friendly_name": "Tesla Wall Connector Total power"},
      "last_changed": "2026-12-02T10:00:00.123456+00:00", "last_reported": "2026-12-02T10:00:00.123456+00:00",
      "last_updated": "2026-12-02T10:00:00.123456+00:00",
      "context": {"id": "01JE4ZKX7R2B0Y3T6V8W9XAZBC", "parent_id": null, "user_id": null}})
}

// What subscribe_trigger delivers for one state change: the trigger with from_state and to_state.
fn trigger_msg(id: &str) -> serde_json::Value {
    json!({"id": 7, "type": "event", "event": {"variables": {"trigger": {
        "id": "0", "idx": "0", "alias": null, "platform": "state", "entity_id": id,
        "from_state": state(id, "7140"), "to_state": state(id, "7152"), "for": null,
        "attribute": null, "description": format!("state of {id}")}}, "context": {"id": "01JE4ZKX7R2B0Y3T6V8W9XAZBD", "parent_id": null, "user_id": null}}})
}

fn main() -> mlua::Result<()> {
    let lua = Lua::new();
    // As the Quickshell service does: states = { [entity_id] = state string }, replaced on each event.
    lua.load(
        r#"
      function mkstates(n) local t = {} for i=1,n do t["sensor.e"..i] = "on" end return t end
      function on_event(states, msg)
        local t = msg.event.variables.trigger
        local new = {}
        for k, v in pairs(states) do new[k] = v end
        new[t.entity_id] = t.to_state and t.to_state.state or "unknown"
        return new
      end
    "#,
    )
    .exec()?;
    let on_event: Function = lua.globals().get("on_event")?;
    let text = trigger_msg("sensor.tesla_wall_connector_total_power").to_string();
    println!("trigger event: {} bytes of JSON", text.len());
    for n in [150usize, 300, 600] {
        let states: Value = lua.load(format!("return mkstates({n})")).eval()?;
        let r = 20_000u64;
        let t = Instant::now();
        for _ in 0..r {
            let v: serde_json::Value = serde_json::from_str(&text).unwrap();
            let msg = lua.to_value(&v)?;
            black_box(on_event.call::<Value>((states.clone(), msg))?);
        }
        let us = t.elapsed().as_nanos() as f64 / r as f64 / 1000.0;
        println!(
            "{n:>4} entities: {us:>6.1} us per event (parse + convert + copy map); at 20 events/s {:.3}% of a core, at 200/s {:.2}%",
            us * 20.0 / 1e4,
            us * 200.0 / 1e4
        );
    }
    Ok(())
}
