use super::*;
use crate::host::fake_server::{FakeServer, Route};
use crate::testing::{on_main_context, temp_dir};

fn get(url: String) -> Request {
    Request {
        method: "GET".into(),
        url,
        headers: Vec::new(),
        body: None,
        timeout: Duration::from_secs(5),
        pick: None,
    }
}

fn route(status: u32, headers: &[(&str, &str)], body: &str) -> Route {
    let headers = headers.iter().map(|(n, v)| (n.to_string(), v.to_string())).collect();
    Route { status, headers, body: body.into() }
}

fn send(http: &Rc<Http>, request: Request) -> Result<Response, HostError> {
    glib::MainContext::default().block_on(http.clone().send(request))
}

#[test]
fn sends_headers_and_body_and_reads_the_response() {
    on_main_context(|| {
        let server = FakeServer::start().unwrap();
        server.route("/echo", route(201, &[("X-Thing", "a")], "made"));
        let http = Http::new(None);
        let mut request = get(format!("{}/echo", server.url()));
        request.method = "POST".into();
        request.headers = vec![("Content-Type".into(), "application/json".into())];
        request.body = Some("{\"a\":1}".into());
        let response = send(&http, request).unwrap();
        assert_eq!((response.status, response.text.as_str()), (201, "made"));
        assert_eq!(header(&response.headers, "x-thing").as_deref(), Some("a"));
        let hit = &server.hits()[0];
        assert_eq!((hit.method.as_str(), hit.body.as_str()), ("POST", "{\"a\":1}"));
        assert_eq!(header(&hit.headers, "content-type").as_deref(), Some("application/json"));
    });
}

#[test]
fn an_error_status_is_a_response() {
    on_main_context(|| {
        let server = FakeServer::start().unwrap();
        let response = send(&Http::new(None), get(format!("{}/missing", server.url()))).unwrap();
        assert_eq!(response.status, 404);
    });
}

#[test]
fn revalidates_a_cached_response_with_its_etag() {
    on_main_context(|| {
        let dir = temp_dir();
        let server = FakeServer::start().unwrap();
        // Already stale, so the second request revalidates rather than reading the cache.
        let stale = ("Expires", "Thu, 01 Jan 1970 00:00:00 GMT");
        server.route("/n", route(200, &[("ETag", "\"v1\""), stale], "one"));
        let http = Http::new(Some(dir.path()));
        let first = send(&http, get(format!("{}/n", server.url()))).unwrap();
        // libsoup writes the entry in the background.
        http.flush_cache();
        let second = send(&http, get(format!("{}/n", server.url()))).unwrap();
        assert_eq!((second.status, second.text.as_str()), (200, first.text.as_str()));
        let hits = server.hits();
        assert_eq!(hits.len(), 2);
        assert_eq!(header(&hits[1].headers, "if-none-match").as_deref(), Some("\"v1\""));
    });
}

#[test]
fn retry_after_holds_back_the_host() {
    on_main_context(|| {
        let server = FakeServer::start().unwrap();
        server.route("/limited", route(429, &[("Retry-After", "30")], ""));
        let http = Http::new(None);
        let first = send(&http, get(format!("{}/limited", server.url()))).unwrap();
        assert_eq!(first.status, 429);
        let held = send(&http, get(format!("{}/other", server.url()))).unwrap_err();
        assert!(held.message.contains("asked to wait: 30 s more"), "{}", held.message);
        assert_eq!(server.hits().len(), 1, "the held request wasn't sent");
    });
}

#[test]
fn a_hold_is_keyed_by_the_lowercase_host() {
    let http = Http::new(None);
    let response = Response {
        status: 429,
        reason: String::new(),
        headers: vec![("retry-after".into(), "30".into())],
        text: String::new(),
        picked: None,
    };
    http.hold("example.com", &response);
    assert!(http.check_held("example.com").is_err());
    assert!(http.check_held("Example.COM".to_ascii_lowercase().as_str()).is_err());
}

#[test]
fn picks_from_the_body() {
    on_main_context(|| {
        let server = FakeServer::start().unwrap();
        server.route("/rows", route(200, &[], "[{\"id\":1},{\"id\":2}]"));
        let mut request = get(format!("{}/rows", server.url()));
        request.pick = Some("map(.id)".into());
        let response = send(&Http::new(None), request).unwrap();
        assert_eq!(response.picked.as_deref(), Some("[1,2]"));
    });
}

#[test]
fn a_bad_method_or_header_is_an_error_not_a_crash() {
    let url = "http://127.0.0.1:1/";
    let header = |n: &str, v: &str| vec![(n.to_owned(), v.to_owned())];
    assert!(build_message("GE T", url, &[]).is_err());
    assert!(build_message("GET", url, &header("bad name", "x")).is_err());
    assert!(build_message("GET", url, &header("x", "a\r\nb: c")).is_err());
    assert!(build_message("GET", url, &header("", "x")).is_err());
    assert!(build_message("GET", url, &header("x-ok", "fine")).is_ok());
}

#[test]
fn times_out() {
    on_main_context(|| {
        // Accepts and never answers.
        let listener = std::net::TcpListener::bind("127.0.0.1:0").unwrap();
        let mut request = get(format!("http://{}/", listener.local_addr().unwrap()));
        request.timeout = Duration::from_millis(100);
        let error = send(&Http::new(None), request).unwrap_err();
        assert_eq!(error.message, "timed out after 0.1 s");
    });
}

#[test]
fn retry_after_takes_seconds_or_a_date() {
    assert_eq!(retry_after("120"), Some(Duration::from_secs(120)));
    assert_eq!(retry_after("Wed, 21 Oct 2015 07:28:00 GMT"), Some(Duration::ZERO));
    assert_eq!(retry_after("soon"), None);
}

#[test]
fn a_pick_leaves_an_error_response_whole() {
    on_main_context(|| {
        let server = FakeServer::start().unwrap();
        server.route("/down", route(500, &[], "<html>down</html>"));
        let mut request = get(format!("{}/down", server.url()));
        request.pick = Some(".".into());
        let response = send(&Http::new(None), request).unwrap();
        assert_eq!((response.text.as_str(), response.picked), ("<html>down</html>", None));
    });
}

#[test]
fn a_hold_is_capped_and_zero_holds_nothing() {
    let asking = |status, value: &str| Response {
        status,
        reason: String::new(),
        headers: vec![("retry-after".into(), value.into())],
        text: String::new(),
        picked: None,
    };
    assert_eq!(hold_for(&asking(429, "99999999999999999999")), Some(DEFAULT_HOLD));
    assert_eq!(hold_for(&asking(503, "18446744073709551615")), Some(LONGEST_HOLD));
    assert_eq!(hold_for(&asking(503, "0")), Some(Duration::ZERO));
    assert_eq!(hold_for(&asking(200, "30")), None);
}
