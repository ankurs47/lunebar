//! Spike for issue #8: Lua 5.4 (mlua) on the GTK main thread, async work on tokio.
//!
//! Every Lua callback runs as a coroutine whose future is polled by the GLib main context
//! (`glib::spawn_future_local`). Async Lua functions (`bar.sleep`, a fake `bar.http.get`) spawn
//! their work on a tokio runtime and await the JoinHandle, so the coroutine suspends and the main
//! loop keeps running. An instruction-count hook aborts a callback whose current slice (one poll)
//! runs past a budget. Prints PASS/FAIL per check and exits non-zero on any failure.
//!
//! Options (env vars):
//!   SPIKE_N        concurrent callbacks in the responsiveness check (default 100)
//!   SPIKE_BUDGET   slice budget in ms for the instruction hook (default 200)

use std::cell::{Cell, RefCell};
use std::future::Future;
use std::pin::Pin;
use std::rc::Rc;
use std::task::{Context, Poll};
use std::thread::{self, ThreadId};
use std::time::{Duration, Instant};

use gtk4::prelude::*;
use gtk4::{Application, ApplicationWindow, Button, Label, glib};
use gtk4_layer_shell::{Edge, KeyboardMode, Layer, LayerShell};
use mlua::{Function, HookTriggers, IntoLuaMulti, Lua, Value, VmState};

thread_local! {
    static MAIN: Cell<Option<ThreadId>> = const { Cell::new(None) };
    /// When the current poll of a Lua coroutine started; None outside a poll.
    static SLICE_START: Cell<Option<Instant>> = const { Cell::new(None) };
    static OFF_MAIN: Cell<u32> = const { Cell::new(0) };
    static TIMER: RefCell<GapMeter> = RefCell::new(GapMeter::default());
    static FRAMES: RefCell<GapMeter> = RefCell::new(GapMeter::default());
    static FAILED: Cell<bool> = const { Cell::new(false) };
    static LUA: RefCell<Option<Lua>> = const { RefCell::new(None) };
    /// Lua threads (by pointer) currently driven as callback coroutines.
    static DRIVEN: RefCell<std::collections::HashSet<usize>> = RefCell::default();
    static COUNTS: Cell<(u32, u32)> = const { Cell::new((0, 0)) };
    static STATUS: RefCell<Option<Label>> = const { RefCell::new(None) };
}

fn env_u64(name: &str, default: u64) -> u64 {
    std::env::var(name)
        .ok()
        .and_then(|v| v.parse().ok())
        .unwrap_or(default)
}

fn check(name: &str, ok: bool, detail: impl std::fmt::Display) {
    if !ok {
        FAILED.set(true);
    }
    COUNTS.set((COUNTS.get().0 + ok as u32, COUNTS.get().1 + 1));
    let (pass, total) = COUNTS.get();
    set_status(&format!("{pass}/{total} pass, last: {name}"));
    println!("{} {name}: {detail}", if ok { "PASS" } else { "FAIL" });
}

fn set_status(text: &str) {
    STATUS.with_borrow(|l| {
        if let Some(l) = l {
            l.set_text(text);
        }
    });
}

fn note_thread() {
    if Some(thread::current().id()) != MAIN.get() {
        OFF_MAIN.set(OFF_MAIN.get() + 1);
    }
}

/// Largest gap between ticks of a GLib timer or the frame clock, since the last reset.
#[derive(Default)]
struct GapMeter {
    last: Option<Instant>,
    max: Duration,
}

impl GapMeter {
    fn tick(&mut self) {
        let now = Instant::now();
        if let Some(last) = self.last {
            self.max = self.max.max(now - last);
        }
        self.last = Some(now);
    }
}

fn reset_meters() {
    let fresh = || GapMeter {
        last: Some(Instant::now()),
        max: Duration::ZERO,
    };
    TIMER.with_borrow_mut(|m| *m = fresh());
    FRAMES.with_borrow_mut(|m| *m = fresh());
}

fn max_gaps() -> (Duration, Duration) {
    (TIMER.with_borrow(|m| m.max), FRAMES.with_borrow(|m| m.max))
}

/// Marks each poll as a slice so the instruction hook can time it.
struct Sliced<F>(Pin<Box<F>>);

impl<F: Future> Future for Sliced<F> {
    type Output = F::Output;
    fn poll(mut self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<F::Output> {
        SLICE_START.set(Some(Instant::now()));
        let out = self.0.as_mut().poll(cx);
        SLICE_START.set(None);
        out
    }
}

/// Runs a Lua callback as a coroutine on the GLib main context.
fn spawn_callback<A: IntoLuaMulti + 'static>(
    f: Function,
    args: A,
) -> glib::JoinHandle<mlua::Result<Value>> {
    glib::spawn_future_local(Sliced(Box::pin(async move {
        let lua = LUA.with_borrow(|l| l.clone()).expect("lua");
        let th = lua.create_thread(f)?;
        th.set_hook(HOOK_TRIGGERS, budget_hook)?;
        let ptr = th.to_pointer() as usize;
        DRIVEN.with_borrow_mut(|d| d.insert(ptr));
        let out = th.into_async::<Value>(args)?.await;
        DRIVEN.with_borrow_mut(|d| d.remove(&ptr));
        out
    })))
}

/// Wraps an async function so it raises a clear error unless it runs in a coroutine the bar is
/// driving. Without this, mlua gives "attempt to yield from outside a coroutine" at config load,
/// and inside the user's own coroutine.wrap the call silently returns mlua's pending marker.
fn guarded(lua: &Lua, name: &str, raw: Function) -> mlua::Result<Function> {
    let main = lua.current_thread().to_pointer() as usize;
    let guard = lua.create_function(move |lua, name: String| {
        let cur = lua.current_thread().to_pointer() as usize;
        if DRIVEN.with_borrow(|d| d.contains(&cur)) {
            Ok(())
        } else if cur == main {
            Err(mlua::Error::runtime(format!(
                "{name} is async and can't run at config load; call it from a callback (poll, click, signal handler)"
            )))
        } else {
            Err(mlua::Error::runtime(format!(
                "{name} is async and can't run inside coroutine.wrap/coroutine.create; call it directly from the callback"
            )))
        }
    })?;
    lua.load("local guard, raw, name = ...\nreturn function(...) guard(name) return raw(...) end")
        .set_name("=guard")
        .call((guard, raw, name))
}

fn install_api(lua: &Lua, rt: tokio::runtime::Handle) -> mlua::Result<()> {
    let bar = lua.create_table()?;
    let start = Instant::now();
    bar.set(
        "now_ms",
        lua.create_function(move |_, ()| Ok(start.elapsed().as_millis() as u64))?,
    )?;

    let h = rt.clone();
    let sleep = lua.create_async_function(move |_, ms: u64| {
        let h = h.clone();
        async move {
            note_thread();
            h.spawn(async move { tokio::time::sleep(Duration::from_millis(ms)).await })
                .await
                .map_err(mlua::Error::external)?;
            note_thread();
            Ok(())
        }
    })?;
    bar.set("sleep", guarded(lua, "bar.sleep", sleep)?)?;

    let http = lua.create_table()?;
    let h = rt;
    let get = lua.create_async_function(move |_, url: String| {
        let h = h.clone();
        async move {
            note_thread();
            let res = h
                .spawn(async move {
                    tokio::time::sleep(Duration::from_millis(100 + url.len() as u64 % 50)).await;
                    let worker = thread::current().name().unwrap_or("?").to_owned();
                    if url.starts_with("fail") {
                        Err(format!("GET {url}: connection refused"))
                    } else {
                        Ok(format!("body of {url} from {worker}"))
                    }
                })
                .await
                .map_err(mlua::Error::external)?;
            note_thread();
            res.map_err(mlua::Error::runtime)
        }
    })?;
    http.set("get", guarded(lua, "bar.http.get", get)?)?;
    bar.set("http", http)?;
    lua.globals().set("bar", bar)?;

    lua.set_hook(HOOK_TRIGGERS, budget_hook)
}

const HOOK_TRIGGERS: HookTriggers = HookTriggers::new().every_nth_instruction(10_000);

/// Errors once the current slice has run past the budget. In mlua 0.12 hooks are per Lua thread
/// (`Lua::set_hook` covers only the main thread), so every callback coroutine installs it too.
fn budget_hook(_: &Lua, _: &mlua::debug::Debug) -> mlua::Result<VmState> {
    let budget = Duration::from_millis(env_u64("SPIKE_BUDGET", 200));
    match SLICE_START.get() {
        Some(t) if t.elapsed() > budget => Err(mlua::Error::runtime(format!(
            "callback ran for more than {} ms without yielding; stopped",
            budget.as_millis()
        ))),
        _ => Ok(VmState::Continue),
    }
}

async fn run_checks(lua: Rc<Lua>, button: Button) -> mlua::Result<()> {
    let g = lua.globals();
    let get = |name: &str| g.get::<Function>(name);

    // 1. Threads.
    let main_name = thread::current().name().unwrap_or("?").to_owned();
    check(
        "lua on main thread",
        MAIN.get() == Some(thread::current().id()),
        &main_name,
    );

    // 2. Suspend and resume.
    let t = Instant::now();
    let r = spawn_callback(get("sequential")?, ())
        .await
        .expect("join")?;
    let r = r.as_table().expect("table").clone();
    let body: String = r.get("body")?;
    let pcall_ok: bool = r.get("pcall_ok")?;
    let pcall_err: String = r.get("pcall_err")?;
    check(
        "coroutine suspends and resumes",
        r.get::<u64>("slept")? >= 50 && body.contains("tokio-rt-worker"),
        format!(
            "slept {} ms, body {body:?}, total {:?}",
            r.get::<u64>("slept")?,
            t.elapsed()
        ),
    );
    check(
        "async error caught by pcall",
        !pcall_ok && pcall_err.contains("connection refused"),
        &pcall_err,
    );
    check(
        "async fns resume on the main thread",
        OFF_MAIN.get() == 0,
        format!("{} off-main polls", OFF_MAIN.get()),
    );

    // 3. A GTK signal handler that suspends.
    let (tx, rx) = futures_channel();
    let on_click = get("on_click")?;
    button.connect_clicked(move |_| {
        let tx = tx.clone();
        let h = spawn_callback(on_click.clone(), ());
        glib::spawn_future_local(async move {
            let v = h.await.expect("join").map(|v| format!("{v:?}"));
            set_status(&format!("on_click -> {v:?}"));
            tx.borrow_mut().replace(v);
        });
    });
    button.emit_clicked();
    let r = wait_for(&rx).await;
    check(
        "GTK click runs a suspending callback",
        matches!(&r, Ok(s) if s.contains("clicked")),
        format!("{r:?}"),
    );

    // 4. Responsiveness with N concurrent suspended callbacks.
    for n in [env_u64("SPIKE_N", 100), 10_000] {
        reset_meters();
        let t = Instant::now();
        let f = get("concurrent")?;
        let handles: Vec<_> = (0..n).map(|i| spawn_callback(f.clone(), i)).collect();
        let mut ok = 0;
        for h in handles {
            if let Ok(Value::String(s)) = h.await.expect("join") {
                ok += s.to_str()?.contains("example.com") as u64;
            }
        }
        let wall = t.elapsed();
        let (timer, frames) = max_gaps();
        let label = format!("{n} concurrent suspended callbacks");
        let detail = format!(
            "{ok}/{n} ok, wall {wall:?} (each sleeps 200-1000 ms + GET), max 10 ms-timer gap {timer:?}, max frame gap {frames:?}"
        );
        if n == 10_000 {
            println!("INFO {label}: {detail}");
        } else {
            check(
                &label,
                ok == n && wall < Duration::from_millis(1500) && timer < Duration::from_millis(50),
                detail,
            );
        }
    }

    // 5. Runaway code is stopped; the bar keeps going.
    let budget = env_u64("SPIKE_BUDGET", 200);
    for name in ["runaway", "runaway_after_resume"] {
        reset_meters();
        let t = Instant::now();
        let r = spawn_callback(get(name)?, ()).await.expect("join");
        let took = t.elapsed();
        let (timer, _) = max_gaps();
        let msg = match &r {
            Err(e) => e.to_string().lines().next().unwrap_or("").to_owned(),
            Ok(v) => format!("returned {v:?}"),
        };
        check(
            &format!("hook stops {name}"),
            r.is_err()
                && msg.contains("without yielding")
                && timer < Duration::from_millis(budget + 100),
            format!("{msg:?} after {took:?}, max timer gap {timer:?}"),
        );
    }
    let r = spawn_callback(get("alive")?, ()).await.expect("join");
    check(
        "bar alive after runaway",
        matches!(&r, Ok(Value::String(s)) if s == "alive"),
        format!("{r:?}"),
    );

    // 6. Async call outside a coroutine (config load).
    let r = lua.load("bar.sleep(10)").set_name("init.lua").exec();
    let msg = r.as_ref().err().map(|e| e.to_string()).unwrap_or_default();
    let first = msg.lines().next().unwrap_or("");
    check(
        "clear error for async call at config load",
        first.contains("can't run at config load"),
        first,
    );

    // 7. Async call inside the user's own coroutine.wrap.
    let r = spawn_callback(get("inside_user_coroutine")?, ())
        .await
        .expect("join");
    let msg = r
        .as_ref()
        .err()
        .map(|e| e.to_string())
        .unwrap_or_else(|| format!("{r:?}"));
    let first = msg.lines().next().unwrap_or("");
    check(
        "clear error for async call inside coroutine.wrap",
        first.contains("coroutine.wrap"),
        first,
    );

    set_status(&format!(
        "done: {}/{} pass. Click the button to run a Lua coroutine.",
        COUNTS.get().0,
        COUNTS.get().1
    ));
    Ok(())
}

type Slot = Rc<RefCell<Option<mlua::Result<String>>>>;

fn futures_channel() -> (Slot, Slot) {
    let s: Slot = Rc::default();
    (s.clone(), s)
}

async fn wait_for(slot: &Slot) -> mlua::Result<String> {
    loop {
        if let Some(v) = slot.borrow_mut().take() {
            return v;
        }
        glib::timeout_future(Duration::from_millis(5)).await;
    }
}

fn main() -> glib::ExitCode {
    MAIN.set(Some(thread::current().id()));
    let rt = tokio::runtime::Builder::new_multi_thread()
        .worker_threads(2)
        .enable_time()
        .build()
        .expect("tokio runtime");
    let lua = Rc::new(Lua::new());
    install_api(&lua, rt.handle().clone()).expect("api");
    LUA.set(Some((*lua).clone()));
    lua.load(include_str!("spike.lua"))
        .set_name("spike.lua")
        .exec()
        .expect("load spike.lua");

    let app = Application::builder()
        .application_id("dev.lunebar.spike.luaasync")
        .flags(gtk4::gio::ApplicationFlags::NON_UNIQUE)
        .build();
    app.connect_activate(move |app| {
        let label = Label::new(Some("0"));
        let button = Button::with_label("click (Lua coroutine)");
        let status = Label::new(Some("running checks"));
        STATUS.set(Some(status.clone()));
        let hbox = gtk4::Box::new(gtk4::Orientation::Horizontal, 12);
        hbox.append(&Label::new(Some("lua-async spike #8")));
        hbox.append(&label);
        hbox.append(&button);
        hbox.append(&status);
        let win = ApplicationWindow::builder()
            .application(app)
            .child(&hbox)
            .build();
        win.init_layer_shell();
        win.set_namespace(Some("lunebar-spike"));
        win.set_layer(Layer::Top);
        win.set_keyboard_mode(KeyboardMode::None);
        for edge in [Edge::Top, Edge::Left, Edge::Right] {
            win.set_anchor(edge, true);
        }
        win.auto_exclusive_zone_enable();
        win.add_tick_callback(|_, _| {
            FRAMES.with_borrow_mut(GapMeter::tick);
            glib::ControlFlow::Continue
        });
        let ticks = Cell::new(0u64);
        glib::timeout_add_local(Duration::from_millis(10), move || {
            TIMER.with_borrow_mut(GapMeter::tick);
            ticks.set(ticks.get() + 1);
            label.set_text(&ticks.get().to_string());
            glib::ControlFlow::Continue
        });
        win.present();

        let lua = lua.clone();
        let app = app.clone();
        glib::spawn_future_local(async move {
            if let Err(e) = run_checks(lua, button).await {
                check("checks ran", false, e);
            }
            // Headless runs exit; on a desktop the bar stays up so the button can be clicked.
            if std::env::var_os("SPIKE_EXIT").is_some() {
                app.quit();
            }
        });
    });
    let code = app.run_with_args::<&str>(&[]);
    drop(rt);
    if FAILED.get() {
        glib::ExitCode::FAILURE
    } else {
        code
    }
}
