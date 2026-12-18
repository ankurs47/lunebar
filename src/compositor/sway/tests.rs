// The backend against a fake Sway: a socket that answers each query from `REPLIES` (as Sway 1.12
// sends them, trimmed), records commands, and hands the subscribed connection to the test to send
// events on.
use std::collections::HashMap;
use std::io::{Read, Write};
use std::os::unix::net::{UnixListener, UnixStream};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::mpsc::{Receiver, Sender, channel};
use std::sync::{Arc, Mutex};

use super::ipc::{EVENT, MODE_EVENT, SUBSCRIBE};
use super::ipc::{GET_BINDING_STATE, GET_INPUTS, GET_TREE, GET_WORKSPACES, RUN_COMMAND, frame};
use super::messages::{QUERIES, Snapshot};
use super::*;
use crate::testing::{TempDir, block_on, on_main_context, run_until, temp_dir};

const WORKSPACES: &str = r#"[
    {"id":4,"type":"workspace","name":"1","num":1,"output":"HEADLESS-1","focused":true,"visible":true,"urgent":false},
    {"id":6,"type":"workspace","name":"2","num":2,"output":"HEADLESS-1","focused":false,"visible":false,"urgent":true},
    {"id":9,"type":"workspace","name":"web","num":-1,"output":"HEADLESS-2","focused":false,"visible":true,"urgent":false}]"#;

const TREE: &str = r#"{"id":1,"type":"root","name":"root","nodes":[
    {"id":2147483647,"type":"output","name":"__i3","nodes":[
        {"id":2147483646,"type":"workspace","name":"__i3_scratch","nodes":[],"floating_nodes":[
            {"id":20,"type":"floating_con","name":"hidden","app_id":"foot","pid":3}]}]},
    {"id":3,"type":"output","name":"HEADLESS-1","nodes":[
        {"id":4,"type":"workspace","name":"1","nodes":[
            {"id":5,"type":"con","name":"foot","app_id":"foot","pid":1,"focused":true,
             "urgent":false,"fullscreen_mode":0,"shell":"xdg_shell","window_properties":null,
             "nodes":[],"floating_nodes":[]}],
         "floating_nodes":[
            {"id":8,"type":"floating_con","name":"GIMP","app_id":null,"pid":2,"fullscreen_mode":1,
             "shell":"xwayland","window_properties":{"class":"Gimp","instance":"gimp"}}]},
        {"id":6,"type":"workspace","name":"2","nodes":[
            {"id":10,"type":"con","name":null,"layout":"splitv","nodes":[
                {"id":11,"type":"con","name":"mail","app_id":"thunderbird","pid":4,"urgent":true}]}],
         "floating_nodes":[]}]},
    {"id":7,"type":"output","name":"HEADLESS-2","nodes":[
        {"id":9,"type":"workspace","name":"web","nodes":[],"floating_nodes":[]}]}]}"#;

const INPUTS: &str = r#"[
    {"identifier":"0:0:pointer","name":"pointer","type":"pointer"},
    {"identifier":"1:1:keyboard","name":"keyboard","type":"keyboard",
     "xkb_layout_names":["English (US)","German"],"xkb_active_layout_name":"German",
     "xkb_active_layout_index":1}]"#;

const BINDING_STATE: &str = r#"{"name":"default"}"#;

const REPLIES: [(u32, &str); 4] = [
    (GET_WORKSPACES, WORKSPACES),
    (GET_TREE, TREE),
    (GET_INPUTS, INPUTS),
    (GET_BINDING_STATE, BINDING_STATE),
];

/// The fixture as a parsed snapshot, for the state's tests.
pub fn snapshot() -> Snapshot {
    let replies: Vec<String> = QUERIES.iter().map(|q| reply_to(*q).to_owned()).collect();
    Snapshot::parse(&replies).expect("the fixture parses")
}

fn reply_to(query: u32) -> &'static str {
    REPLIES.iter().find(|(q, _)| *q == query).map_or("", |(_, r)| r)
}

struct FakeSway {
    _dir: TempDir,
    socket: String,
    replies: Arc<Mutex<HashMap<u32, String>>>,
    commands: Receiver<String>,
    events: Receiver<UnixStream>,
    connections: Arc<AtomicUsize>,
}

impl FakeSway {
    /// Answers commands with `outcome`.
    fn start(outcome: &'static str) -> Self {
        let dir = temp_dir();
        let path = dir.path().join("sway-ipc.sock");
        let listener = UnixListener::bind(&path).expect("a socket");
        let replies: HashMap<_, _> = REPLIES.iter().map(|(q, r)| (*q, (*r).to_owned())).collect();
        let replies = Arc::new(Mutex::new(replies));
        let (sent, commands) = channel();
        let (subscribed, events) = channel();
        let (shared, connections) = (replies.clone(), Arc::new(AtomicUsize::new(0)));
        let accepted = connections.clone();
        std::thread::spawn(move || {
            for stream in listener.incoming().map_while(Result::ok) {
                accepted.fetch_add(1, Ordering::SeqCst);
                answer(stream, &shared, outcome, &sent, &subscribed);
            }
        });
        let socket = path.to_string_lossy().into_owned();
        Self { _dir: dir, socket, replies, commands, events, connections }
    }

    fn set_reply(&self, query: u32, reply: &str) {
        self.replies.lock().expect("the replies").insert(query, reply.to_owned());
    }
}

fn answer(
    mut stream: UnixStream,
    replies: &Mutex<HashMap<u32, String>>,
    outcome: &str,
    commands: &Sender<String>,
    subscribed: &Sender<UnixStream>,
) {
    // Every request until the client closes, as Sway does; a subscription goes to the test.
    while let Some((kind, payload)) = read_message(&mut stream) {
        let reply = match kind {
            SUBSCRIBE => "{\"success\":true}".to_owned(),
            RUN_COMMAND => {
                let _ = commands.send(payload);
                outcome.to_owned()
            }
            query => replies.lock().expect("the replies").get(&query).cloned().unwrap_or_default(),
        };
        let _ = stream.write_all(&frame(kind, &reply));
        if kind == SUBSCRIBE {
            let _ = subscribed.send(stream);
            return;
        }
    }
}

fn read_message(stream: &mut UnixStream) -> Option<(u32, String)> {
    let mut header = [0; 14];
    stream.read_exact(&mut header).ok()?;
    let word = |at: usize| u32::from_ne_bytes([0, 1, 2, 3].map(|i| header[at + i]));
    let mut payload = vec![0; word(6) as usize];
    stream.read_exact(&mut payload).ok()?;
    Some((word(10), String::from_utf8_lossy(&payload).into_owned()))
}

fn connected(fake: &FakeSway) -> (Rc<Sway>, Rc<Items>, Subscription) {
    let (sway, items) = (Rc::new(Sway::new(Some(fake.socket.clone()))), Rc::new(Items::default()));
    let (s, i) = (sway.clone(), items.clone());
    let events = block_on(async move { s.connect(&i).await }).expect("connected");
    (sway, items, events)
}

#[test]
fn connecting_fills_the_lists() {
    on_main_context(|| {
        let fake = FakeSway::start("[{\"success\":true}]");
        let (_sway, items, _events) = connected(&fake);
        assert_eq!(items.workspaces().len(), 3);
        assert_eq!(items.windows().len(), 3);
        assert_eq!(items.keyboard_layouts().current_name(), Some("German"));
        assert_eq!(items.mode(), None);
    });
}

// Sway's IPC socket has a small listen backlog: concurrent connections were refused with EAGAIN
// while it was busy (CI's hotplug churn).
#[test]
fn a_snapshot_comes_over_one_connection() {
    on_main_context(|| {
        let fake = FakeSway::start("[{\"success\":true}]");
        let _connected = connected(&fake);
        // The subscription and the snapshot.
        assert_eq!(fake.connections.load(Ordering::SeqCst), 2);
    });
}

#[test]
fn a_mode_event_applies_in_place_and_others_fetch_a_snapshot() {
    on_main_context(|| {
        let fake = FakeSway::start("[{\"success\":true}]");
        let (_sway, items, _events) = connected(&fake);
        let mut events = fake.events.recv().expect("the subscription");
        let mode = frame(MODE_EVENT, r#"{"change":"resize","pango_markup":true}"#);
        events.write_all(&mode).expect("an event");
        assert!(run_until(|| items.mode().as_deref() == Some("resize")));
        fake.set_reply(GET_WORKSPACES, "[]");
        events.write_all(&frame(EVENT, r#"{"change":"focus"}"#)).expect("an event");
        assert!(run_until(|| items.workspaces().is_empty()));
    });
}

#[test]
fn stopping_frees_the_state() {
    on_main_context(|| {
        let fake = FakeSway::start("[{\"success\":true}]");
        let (sway, _items, events) = connected(&fake);
        let live = Rc::downgrade(sway.live.borrow().as_ref().expect("connected"));
        drop(events);
        sway.stop();
        crate::testing::spin(10);
        assert!(live.upgrade().is_none());
    });
}

#[test]
fn commands_name_workspaces() {
    on_main_context(|| {
        let fake = FakeSway::start("[{\"success\":true}]");
        let (sway, _items, _events) = connected(&fake);
        sway.run(Command::FocusWorkspace("9".into())).expect("a request");
        let mut sent = Vec::new();
        assert!(run_until(|| {
            sent.extend(fake.commands.try_recv());
            !sent.is_empty()
        }));
        assert_eq!(sent, ["workspace --no-auto-back-and-forth \"web\""]);
    });
}

#[test]
fn a_refused_command_is_an_error() {
    on_main_context(|| {
        let failed = r#"[{"success":false,"parse_error":false,"error":"No matching node."}]"#;
        let fake = FakeSway::start(failed);
        let socket = fake.socket.clone();
        let result = block_on(async move { run_command(&socket, "[con_id=1] kill").await });
        assert_eq!(result, Err("No matching node.".to_owned()));
    });
}

#[test]
fn without_a_socket_it_fails() {
    on_main_context(|| {
        let sway = Rc::new(Sway::new(None));
        let result = block_on(async move { sway.connect(&Rc::default()).await.map(|_| ()) });
        assert_eq!(result.err().as_deref(), Some("SWAYSOCK isn't set"));
    });
}

#[test]
fn caps_are_sways_with_capture_from_the_globals() {
    let caps = caps_from(&Globals::default());
    assert!(caps.has(Cap::Modes) && caps.has(Cap::Fullscreen) && caps.has(Cap::MoveWindows));
    assert!(!caps.has(Cap::Columns) && !caps.has(Cap::Overview) && !caps.has(Cap::PopupKeys));
    assert!(!caps.has(Cap::EntryKeys));
    let global = |interface: &str| crate::wayland::Global {
        name: 1,
        interface: interface.into(),
        version: 1,
    };
    let capture = Globals(vec![
        global("ext_image_copy_capture_manager_v1"),
        global("ext_foreign_toplevel_image_capture_source_manager_v1"),
    ]);
    assert!(caps_from(&capture).has(Cap::WindowCapture));
}
