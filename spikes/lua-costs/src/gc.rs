use mlua::{Function, Lua};
use std::time::Instant;

// Live heap of `mb` MB of small tables (like widget state, entity maps), then churn
// as an HA-style service would; report full-collect time and worst pause per callback.
fn run(mb: usize, mode: &str) -> mlua::Result<()> {
    let lua = Lua::new();
    lua.load(if mode == "gen" {
        "collectgarbage(\"generational\")"
    } else {
        "collectgarbage(\"incremental\")"
    })
    .exec()?;
    lua.load(r#"
      live = {}
      function fill(mb)
        local i = 0
        while collectgarbage("count") < mb * 1024 do
          i = i + 1
          live[i] = { id = "sensor.e"..i, state = "on", attrs = { a = i, b = "x"..i } }
        end
      end
      local states = {} for i=1,300 do states["sensor.e"..i] = "on" end
      function churn()
        local new = {}
        for k, v in pairs(states) do new[k] = v end
        new["sensor.e"..math.random(300)] = tostring(math.random())
        local msg = { event = { variables = { trigger = { to_state = { state = "1", attributes = { x = 1, y = "z" } } } } } }
        states = new
      end
    "#).exec()?;
    let fill: Function = lua.globals().get("fill")?;
    fill.call::<()>(mb)?;
    let t = Instant::now();
    lua.gc_collect()?;
    let full = t.elapsed();
    let churn: Function = lua.globals().get("churn")?;
    let (mut worst, mut total) = (0f64, 0f64);
    let n = 50_000;
    for _ in 0..n {
        let t = Instant::now();
        churn.call::<()>(())?;
        let us = t.elapsed().as_nanos() as f64 / 1000.0;
        worst = worst.max(us);
        total += us;
    }
    println!(
        "{mb:>3} MB live, {mode:4}: full collect {:>7.2} ms | churn callback mean {:>5.1} us, worst {:>7.1} us",
        full.as_secs_f64() * 1000.0,
        total / n as f64,
        worst
    );
    Ok(())
}

fn main() -> mlua::Result<()> {
    for mb in [2, 10, 50] {
        for mode in ["inc", "gen"] {
            run(mb, mode)?;
        }
    }
    Ok(())
}
