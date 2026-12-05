// The backend against a fake Niri: a socket that answers the event stream with a snapshot and
// records the requests it gets.
use std::io::{BufRead, BufReader, Write};
use std::os::unix::net::UnixListener;
use std::sync::mpsc::{Receiver, channel};

use gtk::glib::spawn_future_local;

use super::*;
use crate::testing::{TempDir, on_main_context, run_until};

const SNAPSHOT: &str = r#"{"Ok":"Handled"}
{"WorkspacesChanged":{"workspaces":[{"id":1,"idx":1,"name":null,"output":"DP-2","is_urgent":false,"is_active":true,"is_focused":true,"active_window_id":60}]}}
{"WindowsChanged":{"windows":[{"id":60,"title":"t","app_id":"kitty","pid":1,"workspace_id":1,"is_focused":true,"is_floating":false,"is_urgent":false,"layout":{"pos_in_scrolling_layout":[2,1]}}]}}
{"KeyboardLayoutsChanged":{"keyboard_layouts":{"names":["English (US)"],"current_idx":0}}}
{"OverviewOpenedOrClosed":{"is_open":true}}
"#;

// Serves one event stream and one request connection, then sends each request line it reads.
fn fake_niri(dir: &TempDir) -> (String, Receiver<String>) {
    let path = dir.path().join("niri.sock");
    let listener = UnixListener::bind(&path).expect("a socket");
    let (sent, requests) = channel();
    std::thread::spawn(move || {
        let (mut events, _) = listener.accept().expect("the event stream");
        let mut asked = String::new();
        BufReader::new(&events).read_line(&mut asked).expect("a request");
        assert_eq!(asked, "\"EventStream\"\n");
        events.write_all(SNAPSHOT.as_bytes()).expect("the snapshot");
        let (requests, _) = listener.accept().expect("the request connection");
        for line in BufReader::new(requests).lines().map_while(Result::ok) {
            let _ = sent.send(line);
        }
        drop(events);
    });
    (path.to_string_lossy().into_owned(), requests)
}

#[test]
fn connects_publishes_the_snapshot_and_sends_commands() {
    on_main_context(|| {
        let dir = TempDir::new();
        let (path, requests) = fake_niri(&dir);
        let (niri, items) = (Rc::new(Niri::new(Some(path))), Rc::new(Items::default()));
        let result = Rc::new(RefCell::new(None));
        let (n, i, r) = (niri.clone(), items.clone(), result.clone());
        spawn_future_local(async move { *r.borrow_mut() = Some(n.connect(&i).await) });
        assert!(run_until(|| result.borrow().is_some()));
        assert_eq!(result.borrow_mut().take(), Some(Ok(())));
        assert_eq!(items.workspaces()[0].output.as_deref(), Some("DP-2"));
        assert_eq!(items.windows()[0].column, Some(2));
        assert_eq!(items.keyboard_layouts().current_name(), Some("English (US)"));
        assert!(items.overview());

        niri.run(Command::ToggleOverview);
        let mut line = None;
        assert!(run_until(|| {
            line = requests.try_recv().ok();
            line.is_some()
        }));
        assert_eq!(line.as_deref(), Some(r#"{"Action":{"ToggleOverview":{}}}"#));
        niri.stop();
    });
}

#[test]
fn without_a_socket_it_fails() {
    on_main_context(|| {
        let niri = Rc::new(Niri::new(None));
        let result = Rc::new(RefCell::new(None));
        let (n, r) = (niri.clone(), result.clone());
        spawn_future_local(async move { *r.borrow_mut() = Some(n.connect(&Rc::default()).await) });
        assert!(run_until(|| result.borrow().is_some()));
        assert_eq!(result.borrow_mut().take(), Some(Err("NIRI_SOCKET isn't set".to_owned())));
    });
}

#[test]
fn caps_are_niris_with_blur_from_the_globals() {
    let caps = caps_from(&Globals::default());
    assert!(caps.has(Cap::Overview) && caps.has(Cap::Columns) && !caps.has(Cap::Blur));
    assert!(!caps.has(Cap::Fullscreen) && !caps.has(Cap::WindowCapture));
    let blur = wayland::Global {
        name: 1,
        interface: "ext_background_effect_manager_v1".into(),
        version: 1,
    };
    assert!(caps_from(&Globals(vec![blur])).has(Cap::Blur));
}
