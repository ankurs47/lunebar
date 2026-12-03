use mlua::{Function, Lua, LuaSerdeExt, UserData, UserDataMethods, Value};
use serde_json::json;
use std::hint::black_box;
use std::time::Instant;

struct Sig(i64);
impl UserData for Sig {
    fn add_methods<M: UserDataMethods<Self>>(m: &mut M) {
        m.add_method("get", |_, this, ()| Ok(this.0));
    }
}

fn per(label: &str, n: u64, f: impl FnOnce()) {
    let t = Instant::now();
    f();
    let ns = t.elapsed().as_nanos() as f64 / n as f64;
    if ns > 10_000.0 {
        println!("{label:58} {:>10.1} us", ns / 1000.0)
    } else {
        println!("{label:58} {ns:>10.0} ns")
    }
}

fn ha_msg(i: usize) -> serde_json::Value {
    json!({"id": 1, "type": "event", "event": {"c": {format!("light.l{i}"): {"+": {"s": "on", "lu": 1733140000.5,
        "a": {"brightness": 200, "color_mode": "xy", "friendly_name": "Desk lamp", "xy_color": [0.5, 0.4],
              "supported_color_modes": ["xy", "color_temp"], "min_mireds": 153, "max_mireds": 500}}}}}})
}

fn gh_item(i: usize) -> serde_json::Value {
    json!({"id": i.to_string(), "unread": true, "reason": "review_requested", "updated_at": "2026-12-02T10:00:00Z",
        "subject": {"title": "Fix the thing in the widget tree so that it works", "url": "https://api.github.com/repos/o/r/pulls/1", "type": "PullRequest"},
        "repository": {"id": 1, "name": "lunebar", "full_name": "o/lunebar", "private": true, "html_url": "https://github.com/o/lunebar",
            "description": "A Wayland status bar", "owner": {"login": "o", "id": 1, "avatar_url": "https://avatars.githubusercontent.com/u/1",
            "url": "https://api.github.com/users/o", "type": "User", "site_admin": false}},
        "url": "https://api.github.com/notifications/threads/1", "subscription_url": "https://api.github.com/notifications/threads/1/subscription"})
}

fn main() -> mlua::Result<()> {
    let lua = Lua::new();
    let g = lua.globals();
    const N: u64 = 2_000_000;

    lua.load("function lf(x) return x + 1 end").exec()?;
    let lf: Function = g.get("lf")?;

    per("baseline: empty Lua loop iteration", N, || {
        lua.load(format!("for i=1,{N} do end")).exec().unwrap()
    });
    per("baseline: Lua -> Lua function call", N, || {
        lua.load(format!("local f=lf for i=1,{N} do f(i) end"))
            .exec()
            .unwrap()
    });

    g.set("rf", lua.create_function(|_, x: i64| Ok(x + 1))?)?;
    per(
        "Lua -> Rust function (int in, int out), incl. loop",
        N,
        || {
            lua.load(format!("local f=rf for i=1,{N} do f(i) end"))
                .exec()
                .unwrap()
        },
    );

    g.set(
        "rs",
        lua.create_function(|_, s: mlua::LuaString| Ok(s.as_bytes().len()))?,
    )?;
    per("Lua -> Rust function (string arg, borrowed)", N, || {
        lua.load(format!(
            "local f,s=rs,'light.living_room' for i=1,{N} do f(s) end"
        ))
        .exec()
        .unwrap()
    });

    g.set("sig", Sig(7))?;
    per("Lua -> Rust userdata method sig:get()", N, || {
        lua.load(format!("local s=sig for i=1,{N} do s:get() end"))
            .exec()
            .unwrap()
    });

    per("Rust -> Lua function call (int in, int out)", N, || {
        for i in 0..N as i64 {
            black_box(lf.call::<i64>(i).unwrap());
        }
    });

    let short = "light.living_room";
    per("Rust -> Lua string, 17 bytes (interned)", N, || {
        for _ in 0..N {
            black_box(lua.create_string(short).unwrap());
        }
    });
    let kb = "x".repeat(1024);
    per("Rust -> Lua string, 1 KB", N / 4, || {
        for _ in 0..N / 4 {
            black_box(lua.create_string(&kb).unwrap());
        }
    });

    let co_fn: Function = lua.load("return function(x) return x end").eval()?;
    per("new coroutine + resume (per callback)", N / 4, || {
        for i in 0..N / 4 {
            let t = lua.create_thread(co_fn.clone()).unwrap();
            black_box(t.resume::<i64>(i as i64).unwrap());
        }
    });

    // JSON-ish values into Lua tables
    let msg = ha_msg(1);
    println!(
        "\nHA state_changed diff: {} bytes of JSON",
        msg.to_string().len()
    );
    let m = 200_000u64;
    per("serde Value -> Lua table (HA message)", m, || {
        for _ in 0..m {
            black_box(lua.to_value(&msg).unwrap());
        }
    });
    let txt = msg.to_string();
    per(
        "JSON text -> serde Value -> Lua table (HA message)",
        m,
        || {
            for _ in 0..m {
                let v: serde_json::Value = serde_json::from_str(&txt).unwrap();
                black_box(lua.to_value(&v).unwrap());
            }
        },
    );
    per("  of which JSON text -> serde Value only", m, || {
        for _ in 0..m {
            black_box(serde_json::from_str::<serde_json::Value>(&txt).unwrap());
        }
    });
    let lv = lua.to_value(&msg)?;
    per("Lua table -> serde Value (send direction)", m, || {
        for _ in 0..m {
            black_box(lua.from_value::<serde_json::Value>(lv.clone()).unwrap());
        }
    });

    let gh: serde_json::Value = (0..50).map(gh_item).collect::<Vec<_>>().into();
    let ghtxt = gh.to_string();
    println!(
        "\nGitHub notifications page: {} KB of JSON, 50 items",
        ghtxt.len() / 1024
    );
    let k = 2_000u64;
    per("JSON text -> Lua tables (whole page)", k, || {
        for _ in 0..k {
            let v: serde_json::Value = serde_json::from_str(&ghtxt).unwrap();
            black_box(lua.to_value(&v).unwrap());
        }
    });
    let slim: serde_json::Value = gh.as_array().unwrap().iter().map(|i| json!({"id": i["id"], "title": i["subject"]["title"], "repo": i["repository"]["full_name"], "unread": i["unread"]})).collect::<Vec<_>>().into();
    per("  extracted in Rust first, 4 fields x 50 -> Lua", k, || {
        for _ in 0..k {
            let v: serde_json::Value = serde_json::from_str(&ghtxt).unwrap();
            let s: serde_json::Value = v.as_array().unwrap().iter().map(|i| json!({"id": i["id"], "title": i["subject"]["title"], "repo": i["repository"]["full_name"], "unread": i["unread"]})).collect::<Vec<_>>().into();
            black_box(lua.to_value(&s).unwrap());
        }
    });
    per("  slim list -> Lua only", k, || {
        for _ in 0..k {
            black_box(lua.to_value(&slim).unwrap());
        }
    });

    // HA apply() copy cost in Lua for map sizes
    lua.load(r#"
      function mkmap(n) local t = {} for i=1,n do t["light.l"..i] = {state="on", name="L", attributes={brightness=1}} end return t end
      function copy(old) local new = {} for k,v in pairs(old) do new[k]=v end return new end
    "#).exec()?;
    println!();
    for n in [10, 100, 2000] {
        let map: Value = lua.load(format!("return mkmap({n})")).eval()?;
        let copy: Function = g.get("copy")?;
        let r = if n >= 2000 { 2_000 } else { 50_000 };
        per(
            &format!("Lua: copy entity map of {n} (one apply() per message)"),
            r,
            || {
                for _ in 0..r {
                    black_box(copy.call::<Value>(map.clone()).unwrap());
                }
            },
        );
    }
    lua.gc_collect()?;
    println!("\nLua memory after run: {} KB", lua.used_memory() / 1024);
    Ok(())
}
