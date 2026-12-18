// The backend against a fake Hyprland: a request socket that answers each query from `SNAPSHOT`
// (replies as Hyprland 0.57 sends them, trimmed) and records commands, and an event socket the
// test writes to.
use std::collections::HashMap;
use std::io::{Read, Write};
use std::os::unix::net::{UnixListener, UnixStream};
use std::sync::mpsc::{Receiver, Sender, channel};
use std::sync::{Arc, Mutex};

use super::*;
use crate::testing::{TempDir, block_on, on_main_context, run_until, temp_dir};

pub const SNAPSHOT: [(&str, &str); 6] = [
    (
        "j/monitors",
        r#"[{"id": 0, "name": "DP-1", "description": "", "width": 1920, "height": 1080,
            "activeWorkspace": {"address": "1", "id": 1, "type": "normal", "name": "1"},
            "specialWorkspace": {"address": "", "type": "", "name": ""},
            "scale": 1, "focused": true, "dpmsStatus": true, "disabled": false}]"#,
    ),
    (
        "j/workspaces",
        r#"[{"address": "3", "id": 3, "type": "normal", "name": "3", "monitor": "DP-1", "monitorID": 0,
             "windows": 1, "hasfullscreen": true, "lastwindow": "0x5653eec7d490"},
            {"address": "1", "id": 1, "type": "normal", "name": "1", "monitor": "DP-1", "monitorID": 0,
             "windows": 1, "hasfullscreen": false, "lastwindow": "0x5653edaa7970"},
            {"id": -1337, "name": "web", "monitor": "DP-1", "monitorID": 0, "windows": 0},
            {"id": -98, "name": "special:magic", "monitor": "DP-1", "monitorID": 0, "windows": 0}]"#,
    ),
    (
        "j/clients",
        r#"[{"address": "0x5653edaa7970", "mapped": true, "hidden": false, "at": [26, 21],
             "workspace": {"address": "1", "id": 1, "type": "normal", "name": "1"}, "floating": false,
             "monitor": 0, "class": "foot", "title": "foot", "initialClass": "foot", "pid": 2,
             "xwayland": false, "pinned": false, "fullscreen": 0, "fullscreenClient": 0,
             "focusHistoryID": 0},
            {"address": "0x5653eec7d490", "mapped": true, "hidden": false,
             "workspace": {"id": 3, "name": "3"}, "floating": true, "monitor": 0,
             "class": "firefox", "title": "Mozilla Firefox", "fullscreen": 2},
            {"address": "0x5653eec49010", "mapped": false, "hidden": false,
             "workspace": {"id": 1, "name": "1"}, "floating": false, "monitor": 0,
             "class": "", "title": "", "fullscreen": 0}]"#,
    ),
    (
        "j/devices",
        r#"{"mice": [], "keyboards": [{"address": "0x1", "name": "wl_keyboard", "rules": "",
            "model": "", "layout": "us,de", "variant": "", "options": "", "active_layout_index": 1,
            "active_keymap": "German", "capsLock": false, "numLock": false, "main": true}]}"#,
    ),
    ("j/activewindow", r#"{"address": "0x5653edaa7970", "class": "foot", "title": "foot"}"#),
    ("j/submap", "\"default\"\n"),
];

// What the fake answers: the snapshot's replies (changeable), `ok` to anything else.
struct FakeHyprland {
    _dir: TempDir,
    runtime: String,
    replies: Arc<Mutex<HashMap<String, String>>>,
    requests: Receiver<String>,
    events: Receiver<UnixStream>,
}

impl FakeHyprland {
    fn start(status: &'static str) -> Self {
        let dir = temp_dir();
        let instance = dir.path().join("hypr/test");
        std::fs::create_dir_all(&instance).expect("the instance dir");
        let mut replies: HashMap<_, _> =
            SNAPSHOT.iter().map(|(q, r)| ((*q).to_owned(), (*r).to_owned())).collect();
        replies.insert("j/status".into(), status.to_owned());
        let replies = Arc::new(Mutex::new(replies));
        let (sent, requests) = channel();
        let (accepted, events) = channel();
        answer(
            UnixListener::bind(instance.join(".socket.sock")).expect("a socket"),
            replies.clone(),
            sent,
        );
        accept(UnixListener::bind(instance.join(".socket2.sock")).expect("a socket"), accepted);
        let runtime = dir.path().to_string_lossy().into_owned();
        Self { _dir: dir, runtime, replies, requests, events }
    }

    fn backend(&self) -> Rc<Hyprland> {
        Rc::new(Hyprland::new(Some(self.runtime.clone()), Some("test".into())))
    }

    fn reply(&self, query: &str, reply: &str) {
        self.replies.lock().expect("the replies").insert(query.into(), reply.into());
    }

    // How many times `query` was asked, once `n` have come.
    fn asked(&self, query: &str, n: usize) -> usize {
        let mut count = 0;
        run_until(|| {
            count += self.requests.try_iter().filter(|r| r == query).count();
            count >= n
        });
        count
    }

    // Requests that aren't snapshot queries, waiting for `n` of them.
    fn commands(&self, n: usize) -> Vec<String> {
        let mut seen = Vec::new();
        run_until(|| {
            seen.extend(self.requests.try_iter().filter(|r| !r.starts_with("j/")));
            seen.len() >= n
        });
        seen
    }
}

// Answers each connection's one request, then closes it. The request is recorded before the
// answer, and a reply starting `slow:` comes after a pause, so a test can act while it's awaited.
fn answer(
    listener: UnixListener,
    replies: Arc<Mutex<HashMap<String, String>>>,
    sent: Sender<String>,
) {
    std::thread::spawn(move || {
        for mut connection in listener.incoming().map_while(Result::ok) {
            let mut request = [0; 1024];
            let n = connection.read(&mut request).unwrap_or_default();
            let request = String::from_utf8_lossy(&request[..n]).into_owned();
            let reply = replies.lock().expect("the replies").get(&request).cloned();
            let _ = sent.send(request);
            let reply = reply.unwrap_or_else(|| "ok".into());
            let reply = reply.strip_prefix("slow:").map_or(reply.as_str(), |rest| {
                std::thread::sleep(Duration::from_millis(200));
                rest
            });
            let _ = connection.write_all(reply.as_bytes());
        }
    });
}

fn accept(listener: UnixListener, accepted: Sender<UnixStream>) {
    std::thread::spawn(move || {
        for connection in listener.incoming().map_while(Result::ok) {
            let _ = accepted.send(connection);
        }
    });
}

// The backend connected to `fake`, what keeps it running, and the fake's end of the event stream.
fn connected(
    fake: &FakeHyprland,
    items: &Rc<Items>,
) -> (Rc<Hyprland>, (Stream, Rc<Live>), UnixStream) {
    let (hyprland, i) = (fake.backend(), items.clone());
    let h = hyprland.clone();
    let running = block_on(async move { h.connect(&i).await }).unwrap_or_else(|e| panic!("{e}"));
    let stream = fake.events.recv_timeout(Duration::from_secs(2)).expect("the event stream");
    (hyprland, running, stream)
}

#[test]
fn connecting_publishes_the_first_snapshot() {
    on_main_context(|| {
        let fake = FakeHyprland::start(r#"{"configProvider": "lua"}"#);
        let items = Rc::new(Items::default());
        let (hyprland, _running, _events) = connected(&fake, &items);
        assert_eq!(hyprland.syntax.get(), Syntax::Lua);
        assert_eq!(items.workspaces().len(), 3);
        assert_eq!(items.windows()[1].app_id, "firefox");
        assert_eq!(items.keyboard_layouts().current_name(), Some("de"));
        assert_eq!(items.mode(), None);
    });
}

#[test]
fn events_apply_in_place_or_fetch_a_new_snapshot() {
    on_main_context(|| {
        let fake = FakeHyprland::start("unknown request");
        let items = Rc::new(Items::default());
        let (_hyprland, _running, mut events) = connected(&fake, &items);
        events.write_all(b"submap>>resize\nwindowtitlev2>>5653edaa7970,vim\n").expect("events");
        assert!(run_until(|| items.mode().is_some()));
        assert_eq!(items.windows()[0].title, "vim");
        fake.reply("j/submap", "\"resize\"");
        fake.reply("j/activewindow", "{}");
        events.write_all(b"workspacev2>>3,3\n").expect("an event");
        assert!(run_until(|| items.windows().iter().all(|w| !w.focused)));
        assert_eq!(items.mode().as_deref(), Some("resize"));
    });
}

#[test]
fn an_event_during_a_failed_fetch_fetches_again() {
    on_main_context(|| {
        let fake = FakeHyprland::start("{}");
        let (_hyprland, (_events, live), _stream) = connected(&fake, &Rc::default());
        fake.asked("j/clients", 1);
        fake.reply("j/clients", "slow:unknown request");
        crate::compositor::refetch::refresh(&live);
        // The second comes while the first fetch, bound to fail, awaits its answer.
        fake.asked("j/clients", 1);
        crate::compositor::refetch::refresh(&live);
        assert_eq!(fake.asked("j/clients", 1), 1, "fetched again");
    });
}

#[test]
fn an_in_place_event_during_a_fetch_fetches_again() {
    on_main_context(|| {
        let fake = FakeHyprland::start("{}");
        let (_hyprland, (_events, live), mut events) = connected(&fake, &Rc::default());
        fake.asked("j/clients", 1);
        fake.reply("j/clients", "slow:[]");
        crate::compositor::refetch::refresh(&live);
        // The fetch under way began before this event, so its snapshot may not show it.
        events.write_all(b"submap>>resize\n").expect("an event");
        assert_eq!(fake.asked("j/clients", 2), 2, "fetched again");
    });
}

#[test]
fn commands_use_the_configs_syntax_and_a_connection_each() {
    on_main_context(|| {
        let fake = FakeHyprland::start(r#"{"configProvider": "hyprlang"}"#);
        let (hyprland, _running, _events) = connected(&fake, &Rc::default());
        hyprland.run(Command::FocusWorkspace("3".into())).expect("a request");
        hyprland.run(Command::NextKeyboardLayout).expect("a request");
        let mut commands = fake.commands(2);
        commands.sort();
        assert_eq!(commands, ["dispatch workspace 3", "switchxkblayout current next"]);
    });
}

#[test]
fn a_refused_command_is_an_error() {
    on_main_context(|| {
        let fake = FakeHyprland::start("{}");
        fake.reply("dispatch exit", "error: no");
        let path = format!("{}/hypr/test/.socket.sock", fake.runtime);
        assert_eq!(
            block_on(async move { dispatch(&path, "dispatch exit").await }),
            Err("error: no".into())
        );
    });
}

#[test]
fn without_an_instance_it_fails() {
    on_main_context(|| {
        let hyprland = Rc::new(Hyprland::new(Some("/run".into()), None));
        let result = block_on(async move { hyprland.connect(&Rc::default()).await.map(|_| ()) });
        assert_eq!(result, Err("HYPRLAND_INSTANCE_SIGNATURE isn't set".to_owned()));
    });
}

#[test]
fn caps_are_hyprlands_with_blur_and_capture_from_the_globals() {
    let caps = caps_from(&Globals::default());
    assert!(caps.has(Cap::Modes) && caps.has(Cap::Fullscreen) && caps.has(Cap::PopupKeys));
    assert!(caps.has(Cap::EntryKeys));
    assert!(!caps.has(Cap::Overview) && !caps.has(Cap::Columns) && !caps.has(Cap::Blur));
    let global = |interface: &str| crate::wayland::Global {
        name: 1,
        interface: interface.into(),
        version: 1,
    };
    let all = Globals(vec![
        global("ext_background_effect_manager_v1"),
        global("ext_image_copy_capture_manager_v1"),
        global("ext_foreign_toplevel_image_capture_source_manager_v1"),
    ]);
    assert!(caps_from(&all).has(Cap::Blur) && caps_from(&all).has(Cap::WindowCapture));
}
