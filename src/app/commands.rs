// The bar's answers to `lunebar msg` (ipc.md, "Commands"): plain JSON, which the client prints as
// text or as is. The client checked the command line; a raw socket request is taken as it comes.
use std::rc::Rc;

use futures_channel::oneshot;
use futures_util::future::{FutureExt, LocalBoxFuture, ready};
use serde_json::{Value as Json, json};

use super::hides::{Action, Bar};
use super::{App, outputs};
use crate::bridge::IpcKind;
use crate::compositor::caps::Cap;
use crate::engine::Value;
use crate::ipc::protocol::{from_json, to_json};
use crate::ipc::{Reply, Request};

impl App {
    pub(super) fn answer(self: &Rc<Self>, request: Request) -> LocalBoxFuture<'static, Reply> {
        match request.command.as_str() {
            "open" | "close" | "toggle" => self.dropdown(request),
            "bar" => self.after_reload(move |app| app.bar(&request)),
            "call" => self.call(&request),
            "reload" => self.reload_and_wait(),
            "quit" => {
                self.quitting.set(true);
                ready(Ok(Json::Null)).boxed_local()
            }
            "info" => ready(Ok(self.info())).boxed_local(),
            "outputs" => ready(Ok(self.outputs())).boxed_local(),
            "services" => self.services_list(),
            other => ready(Err(format!("unknown command '{other}'"))).boxed_local(),
        }
    }

    // `services`: the built-ins, then the config's own (`bar.service`), which its runtime lists.
    fn services_list(&self) -> LocalBoxFuture<'static, Reply> {
        let Json::Array(mut all) = to_json(&self.services.describe()) else {
            return ready(Ok(Json::Null)).boxed_local();
        };
        let custom = self
            .active
            .borrow()
            .as_ref()
            .map(|r| r.bridge.ipc_call(IpcKind::Command, "custom_services", Vec::new()));
        async move {
            if let Some(custom) = custom {
                // A runtime that can't answer still has the built-ins to show.
                if let Ok(Json::Array(more)) = custom.await.map(|v| to_json(&v)) {
                    all.extend(more);
                }
            }
            Ok(Json::Array(all))
        }
        .boxed_local()
    }

    // `call`: the handlers' names, or a handler's answer.
    fn call(&self, request: &Request) -> LocalBoxFuture<'static, Reply> {
        let Some(runtime) = self.active.borrow().clone() else {
            return ready(Err("no config is running".to_owned())).boxed_local();
        };
        let Some((name, args)) = request.args.split_first() else {
            let names = runtime.bridge.ipc_names().into_iter().map(Json::from).collect();
            return ready(Ok(Json::Array(names))).boxed_local();
        };
        let Some(name) = name.as_str() else {
            return ready(Err("call: the handler's name is a string".to_owned())).boxed_local();
        };
        let args = args.iter().map(from_json).collect();
        let call = runtime.bridge.ipc_call(IpcKind::Handler, name, args);
        async move { call.await.map(|value| to_json(&value)) }.boxed_local()
    }

    // `open|close|toggle <name> [--output <o>]`: the config's runtime answers with `bar.dropdown`,
    // as `fn(name, { output })`. During a reload, once the new runtime runs (or the old one stays).
    fn dropdown(self: &Rc<Self>, request: Request) -> LocalBoxFuture<'static, Reply> {
        let reloading = self.pending.borrow().is_some().then(|| self.reload_done());
        let weak = Rc::downgrade(self);
        async move {
            if let Some(done) = reloading {
                let _ = done.await;
            }
            let app = weak.upgrade().ok_or("the bar is quitting")?;
            let runtime = app.active.borrow().clone().ok_or("no config is running")?;
            let name = request.args.first().map_or(Value::Null, from_json);
            let options = from_json(&Json::Object(request.options));
            let args = vec![name, options];
            runtime.bridge.ipc_call(IpcKind::Command, &request.command, args).await?;
            Ok(Json::Null)
        }
        .boxed_local()
    }

    // Runs `f` now or, during a reload, once the new runtime has placed its bars (or the old one
    // stays): a bar the reload adds can be named.
    fn after_reload(
        self: &Rc<Self>,
        f: impl FnOnce(&Self) -> Reply + 'static,
    ) -> LocalBoxFuture<'static, Reply> {
        let reloading = self.pending.borrow().is_some().then(|| self.reload_done());
        let weak = Rc::downgrade(self);
        async move {
            if let Some(done) = reloading {
                let _ = done.await;
            }
            f(&*weak.upgrade().ok_or("the bar is quitting")?)
        }
        .boxed_local()
    }

    // `bar show|hide|toggle [<bar>] [--output <o>]`.
    fn bar(&self, request: &Request) -> Reply {
        let word = |i: usize| request.args.get(i).map(|w| w.as_str().ok_or("bar: not a word"));
        let action = Action::parse(word(0).transpose()?)?;
        let name = word(1).transpose()?;
        let output = match request.options.get("output") {
            Some(o) => Some(o.as_str().ok_or("bar: --output is a connector name")?),
            None => None,
        };
        {
            let windows = self.windows.borrow();
            let bars: Vec<Bar> = windows
                .iter()
                .map(|(key, w)| Bar { key, name: &w.options.name, output: &w.output })
                .collect();
            self.hides.borrow_mut().apply(action, &bars, name, output)?;
        }
        self.show_bars();
        Ok(Json::Null)
    }

    // `reload`: answered once the new runtime loaded or failed.
    fn reload_and_wait(self: &Rc<Self>) -> LocalBoxFuture<'static, Reply> {
        let done = self.reload_done();
        self.reload_requested();
        async move {
            match done.await {
                Ok(Ok(())) => Ok(Json::Null),
                Ok(Err(e)) => Err(e),
                Err(_) => Err("the bar quit before the config loaded".to_owned()),
            }
        }
        .boxed_local()
    }

    // Resolves with how the next reload went.
    fn reload_done(&self) -> oneshot::Receiver<Result<(), String>> {
        let (sender, receiver) = oneshot::channel();
        self.reload_waiters.borrow_mut().push(sender);
        receiver
    }

    /// Tells everyone waiting on a reload how it went.
    pub(super) fn reloaded(&self, outcome: &Result<(), String>) {
        for waiter in self.reload_waiters.borrow_mut().drain(..) {
            let _ = waiter.send(outcome.clone());
        }
    }

    fn info(&self) -> Json {
        let caps = self.compositor.caps();
        let caps: Vec<&str> = Cap::ALL.iter().filter(|&&c| caps.has(c)).map(|c| c.name()).collect();
        json!({
            "version": env!("CARGO_PKG_VERSION"),
            "pid": std::process::id(),
            "uptime_s": self.started.elapsed().as_secs(),
            "config_dir": self.config_dir.to_string_lossy(),
            "socket": self.socket.to_string_lossy(),
            "backend": self.compositor.name(),
            "caps": caps,
            "log_level": self.log_level,
        })
    }

    // Each connected output's fields and the bars on it.
    fn outputs(&self) -> Json {
        let windows = self.windows.borrow();
        let connected = outputs::describe_all();
        let described = connected.iter().map(|output| {
            let connector = output.get("connector").as_str().unwrap_or_default();
            let mut bars: Vec<(&str, bool)> = windows
                .values()
                .filter(|w| w.output == connector)
                .map(|w| (w.options.name.as_str(), w.is_shown()))
                .collect();
            bars.sort_unstable();
            let bars: Vec<Json> =
                bars.iter().map(|(b, shown)| json!({ "name": b, "visible": shown })).collect();
            let mut fields = to_json(output);
            if let Json::Object(map) = &mut fields {
                map.insert("bars".into(), Json::Array(bars));
            }
            fields
        });
        Json::Array(described.collect())
    }
}
