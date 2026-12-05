// The backend against a fake Niri: a socket that answers the event stream with a snapshot and
// each later connection's request with `answer`, recording the requests.
use std::io::{BufRead, BufReader, Write};
use std::os::unix::net::UnixListener;
use std::sync::mpsc::{Receiver, channel};
use std::thread::JoinHandle;
use std::time::Duration;

use gtk::glib::spawn_future_local;

use super::*;
use crate::testing::{TempDir, on_main_context, run_until};

// The snapshot in the writes it's sent in: keyboard layouts and overview come late, so the lists
// alone mustn't count as the snapshot.
const SNAPSHOT: [&str; 3] = [
    r#"{"Ok":"Handled"}
{"WorkspacesChanged":{"workspaces":[{"id":1,"idx":1,"name":null,"output":"DP-2","is_urgent":false,"is_active":true,"is_focused":true,"active_window_id":60}]}}
{"WindowsChanged":{"windows":[{"id":60,"title":"t","app_id":"kitty","pid":1,"workspace_id":1,"is_focused":true,"is_floating":false,"is_urgent":false,"layout":{"pos_in_scrolling_layout":[2,1]}}]}}
"#,
    "{\"KeyboardLayoutsChanged\":{\"keyboard_layouts\":{\"names\":[\"English (US)\"],\"current_idx\":0}}}\n",
    "{\"OverviewOpenedOrClosed\":{\"is_open\":true}}\n",
];

// Answers `expected` requests, then ends; join it to see its own assertions fail.
fn fake_niri(
    dir: &TempDir,
    answer: &'static str,
    expected: usize,
) -> (String, Receiver<String>, JoinHandle<()>) {
    let path = dir.path().join("niri.sock");
    let listener = UnixListener::bind(&path).expect("a socket");
    let (sent, requests) = channel();
    let server = std::thread::spawn(move || {
        let (mut events, _) = listener.accept().expect("the event stream");
        let mut asked = String::new();
        BufReader::new(&events).read_line(&mut asked).expect("a request");
        assert_eq!(asked, "\"EventStream\"\n");
        for chunk in SNAPSHOT {
            events.write_all(chunk.as_bytes()).expect("the snapshot");
            std::thread::sleep(Duration::from_millis(20));
        }
        for mut request in listener.incoming().map_while(Result::ok).take(expected) {
            let mut line = String::new();
            BufReader::new(&request).read_line(&mut line).expect("a request");
            let _ = request.write_all(answer.as_bytes());
            let _ = sent.send(line);
        }
    });
    (path.to_string_lossy().into_owned(), requests, server)
}

/// Runs `future` on the main context until it finishes.
fn finish<T: 'static>(future: impl Future<Output = T> + 'static) -> T {
    let result = Rc::new(RefCell::new(None));
    let slot = result.clone();
    spawn_future_local(async move { *slot.borrow_mut() = Some(future.await) });
    assert!(run_until(|| result.borrow().is_some()));
    result.borrow_mut().take().expect("finished")
}

#[test]
fn connecting_waits_for_the_whole_snapshot() {
    on_main_context(|| {
        let dir = TempDir::new();
        let (path, _, server) = fake_niri(&dir, "{\"Ok\":\"Handled\"}\n", 0);
        let (niri, items) = (Rc::new(Niri::new(Some(path))), Rc::new(Items::default()));
        let (n, i) = (niri.clone(), items.clone());
        let events = finish(async move { n.connect(&i).await });
        assert!(events.is_ok(), "{:?}", events.err());
        assert_eq!(items.workspaces()[0].output.as_deref(), Some("DP-2"));
        assert_eq!(items.windows()[0].column, Some(2));
        assert_eq!(items.keyboard_layouts().current_name(), Some("English (US)"));
        assert!(items.overview());
        server.join().expect("the fake niri");
    });
}

#[test]
fn each_command_goes_on_a_connection_of_its_own() {
    on_main_context(|| {
        let dir = TempDir::new();
        let (path, requests, server) = fake_niri(&dir, "{\"Ok\":\"Handled\"}\n", 2);
        let niri = Rc::new(Niri::new(Some(path.clone())));
        let n = niri.clone();
        let _events = finish(async move { n.connect(&Rc::default()).await });
        niri.run(Command::ToggleOverview);
        niri.run(Command::NextKeyboardLayout);
        let mut lines = Vec::new();
        assert!(run_until(|| {
            lines.extend(requests.try_recv());
            lines.len() == 2
        }));
        // Separate connections: either may reach Niri first.
        lines.sort();
        assert_eq!(lines[0], "{\"Action\":{\"SwitchLayout\":{\"layout\":\"Next\"}}}\n");
        assert_eq!(lines[1], "{\"Action\":{\"ToggleOverview\":{}}}\n");
        server.join().expect("the fake niri");
    });
}

#[test]
fn a_refused_command_is_an_error() {
    on_main_context(|| {
        let dir = TempDir::new();
        let (path, _, server) = fake_niri(&dir, "{\"Err\":\"no such window\"}\n", 1);
        let p = path.clone();
        let _events =
            finish(async move { Niri::new(Some(p)).connect(&Rc::default()).await.map(|_| ()) });
        let answer = finish(async move { send(&path, "{}\n").await });
        assert_eq!(answer, Err("no such window".to_owned()));
        server.join().expect("the fake niri");
    });
}

#[test]
fn without_a_socket_it_fails() {
    on_main_context(|| {
        let niri = Rc::new(Niri::new(None));
        let result = finish(async move { niri.connect(&Rc::default()).await.map(|_| ()) });
        assert_eq!(result, Err("NIRI_SOCKET isn't set".to_owned()));
    });
}

#[test]
fn caps_are_niris_with_blur_from_the_globals() {
    let caps = caps_from(&Globals::default());
    assert!(caps.has(Cap::Overview) && caps.has(Cap::Columns) && !caps.has(Cap::Blur));
    assert!(!caps.has(Cap::Fullscreen) && !caps.has(Cap::WindowCapture));
    let blur = crate::wayland::Global {
        name: 1,
        interface: "ext_background_effect_manager_v1".into(),
        version: 1,
    };
    assert!(caps_from(&Globals(vec![blur])).has(Cap::Blur));
}
