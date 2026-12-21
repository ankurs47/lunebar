// HTTP for `bar.http` (api.md, "Network"): libsoup on the main context. Conditional requests come
// from libsoup's cache; a `429` or `503` with `Retry-After` holds back further requests to that
// host until it passes.
use std::cell::RefCell;
use std::collections::HashMap;
use std::path::Path;
use std::rc::Rc;
use std::time::{Duration, Instant};

use gtk::glib::translate::IntoGlib;
use gtk::{gio, glib};
use soup::prelude::*;

use crate::host::pick;
use crate::value::HostError;

const CACHE_BYTES: u32 = 4 << 20;
/// How long a `429` without `Retry-After` holds its host back.
const DEFAULT_HOLD: Duration = Duration::from_secs(60);
/// Caps what a server can ask for.
const LONGEST_HOLD: Duration = Duration::from_secs(3600);

/// One request, as `bar.http` sends it.
pub struct Request {
    pub method: String,
    pub url: String,
    pub headers: Vec<(String, String)>,
    pub body: Option<String>,
    pub timeout: Duration,
    /// A jq program run on the pool over the body as JSON; its result is `picked`.
    pub pick: Option<String>,
}

#[derive(Debug)]
pub struct Response {
    pub status: u32,
    pub reason: String,
    /// Names in lower case, in the order received.
    pub headers: Vec<(String, String)>,
    pub text: String,
    pub picked: Option<String>,
}

/// The process's HTTP session, shared by runtimes so the cache and holds outlive a reload.
pub struct Http {
    session: soup::Session,
    cache: Option<soup::Cache>,
    // Per host: no requests until then.
    held: RefCell<HashMap<String, Instant>>,
}

impl Http {
    /// A session caching in `cache_dir`, or not caching without one.
    pub fn new(cache_dir: Option<&Path>) -> Rc<Self> {
        let session = soup::Session::builder()
            .user_agent(concat!("lunebar/", env!("LUNEBAR_VERSION")))
            .build();
        let cache = cache_dir.map(|dir| {
            let cache = soup::Cache::new(Some(&dir.to_string_lossy()), soup::CacheType::SingleUser);
            cache.set_max_size(CACHE_BYTES);
            cache.load();
            session.add_feature(&cache);
            cache
        });
        Rc::new(Self { session, cache, held: RefCell::default() })
    }

    /// The session, for WebSocket connections.
    pub fn session(&self) -> &soup::Session {
        &self.session
    }

    /// Waits for the cache's background writes, so a test's next request sees the entry.
    #[cfg(test)]
    fn flush_cache(&self) {
        if let Some(cache) = &self.cache {
            cache.flush();
        }
    }

    /// Sends `request`, failing after its timeout; any status is a response.
    pub async fn send(
        self: Rc<Self>,
        request: Request,
        cancel: &gio::Cancellable,
    ) -> Result<Response, HostError> {
        let message = message(&request)?;
        let host = host_of(&message);
        self.check_held(&host)?;
        let sent = self.session.send_and_read_future(&message, glib::Priority::DEFAULT);
        let after = request.timeout.as_secs_f64();
        let body = crate::host::within(request.timeout, cancel, sent, || {
            format!("timed out after {after} s")
        })
        .await?;
        let mut response = response(&message);
        log::debug!(target: "http", "{} {host}: {}", request.method, response.status);
        self.hold(&host, &response);
        // The body goes to the pick as bytes; only a response nobody reduces gets its text.
        match request.pick.filter(|_| is_success(&response)) {
            Some(program) => response.picked = Some(pick::apply_on_pool(program, body).await?),
            None => response.text = String::from_utf8_lossy(&body).into_owned(),
        }
        Ok(response)
    }

    fn check_held(&self, host: &str) -> Result<(), HostError> {
        let now = Instant::now();
        let mut held = self.held.borrow_mut();
        held.retain(|_, until| *until > now);
        match held.get(host) {
            Some(until) => Err(HostError::failed(format!(
                "{host} asked to wait: {} s more",
                (*until - now).as_secs() + 1
            ))),
            None => Ok(()),
        }
    }

    fn hold(&self, host: &str, response: &Response) {
        if let Some(wait) = hold_for(response).filter(|wait| !wait.is_zero()) {
            log::warn!(target: "http", "{host} answered {}: waiting {} s", response.status, wait.as_secs());
            self.held.borrow_mut().insert(host.to_owned(), Instant::now() + wait);
        }
    }
}

impl Drop for Http {
    fn drop(&mut self) {
        if let Some(cache) = &self.cache {
            cache.dump();
        }
    }
}

/// A message for `method` and `url` with `headers`; libsoup asserts on a bad method or header, so
/// they are checked here.
pub(super) fn build_message(
    method: &str,
    url: &str,
    headers: &[(String, String)],
) -> Result<soup::Message, HostError> {
    check_syntax(method, headers)?;
    let message = soup::Message::new(method, url)
        .map_err(|_| HostError::failed(format!("not a URL: {url}")))?;
    if let Some(request_headers) = message.request_headers() {
        for (name, value) in headers {
            request_headers.replace(name, value);
        }
    }
    Ok(message)
}

/// The key a host's `429`/`503` hold is kept under: its name in lowercase.
fn host_of(message: &soup::Message) -> String {
    let host = message.uri().and_then(|uri| uri.host());
    host.map(|h| h.to_ascii_lowercase()).unwrap_or_default()
}

fn check_syntax(method: &str, headers: &[(String, String)]) -> Result<(), HostError> {
    ::http::Method::from_bytes(method.as_bytes())
        .map_err(|_| HostError::invalid(format!("not an HTTP method: {method}")))?;
    for (name, value) in headers {
        ::http::HeaderName::from_bytes(name.as_bytes())
            .map_err(|_| HostError::invalid(format!("not a header name: {name}")))?;
        ::http::HeaderValue::from_str(value)
            .map_err(|_| HostError::invalid(format!("not a value for header {name}")))?;
    }
    Ok(())
}

fn message(request: &Request) -> Result<soup::Message, HostError> {
    let message = build_message(&request.method, &request.url, &request.headers)?;
    if let Some(body) = &request.body {
        let content_type = header(&request.headers, "content-type");
        let bytes = glib::Bytes::from(body.as_bytes());
        message.set_request_body_from_bytes(content_type.as_deref(), Some(&bytes));
    }
    Ok(message)
}

/// The response's status and headers; `text` and `picked` are filled in from the body.
fn response(message: &soup::Message) -> Response {
    let mut headers = Vec::new();
    if let Some(received) = message.response_headers() {
        received.foreach(|name, value| headers.push((name.to_ascii_lowercase(), value.to_owned())));
    }
    Response {
        status: u32::try_from(message.status().into_glib()).unwrap_or_default(),
        reason: message.reason_phrase().map(String::from).unwrap_or_default(),
        headers,
        text: String::new(),
        picked: None,
    }
}

/// Whether a pick applies: other statuses are left whole for the caller's error.
fn is_success(response: &Response) -> bool {
    (200..300).contains(&response.status)
}

/// How long the server asked to be left alone: `Retry-After` on a `429` or `503`, or a minute
/// for a `429` without one.
fn hold_for(response: &Response) -> Option<Duration> {
    if response.status != 429 && response.status != 503 {
        return None;
    }
    let asked = header(&response.headers, "retry-after").and_then(|v| retry_after(&v));
    let wait = asked.or((response.status == 429).then_some(DEFAULT_HOLD))?;
    Some(wait.min(LONGEST_HOLD))
}

/// `Retry-After`: seconds, or an HTTP date.
fn retry_after(value: &str) -> Option<Duration> {
    if let Ok(seconds) = value.trim().parse::<u64>() {
        return Some(Duration::from_secs(seconds));
    }
    let date = soup::date_time_new_from_http_string(value)?;
    let now = glib::DateTime::now_utc().ok()?;
    let seconds = date.difference(&now).as_seconds();
    Some(Duration::from_secs(u64::try_from(seconds).unwrap_or(0)))
}

fn header(headers: &[(String, String)], name: &str) -> Option<String> {
    headers.iter().find(|(n, _)| n.eq_ignore_ascii_case(name)).map(|(_, v)| v.clone())
}

#[cfg(test)]
#[path = "http_tests.rs"]
mod tests;
