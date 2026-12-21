// Sway's i3 IPC transport: each message is `i3-ipc`, the payload's length and the message type
// (both u32 in the host's byte order), then the JSON payload. Events set the type's high bit.
use std::time::Duration;

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use crate::services::compositor::within;

pub const RUN_COMMAND: u32 = 0;
pub const GET_WORKSPACES: u32 = 1;
pub const SUBSCRIBE: u32 = 2;
pub const GET_TREE: u32 = 4;
pub const GET_BINDING_STATE: u32 = 12;
pub const GET_INPUTS: u32 = 100;

/// Set on the type of every event.
pub const EVENT: u32 = 1 << 31;
pub const MODE_EVENT: u32 = EVENT | 2;
pub const WINDOW_EVENT: u32 = EVENT | 3;

const MAGIC: &[u8] = b"i3-ipc";
const HEADER: usize = MAGIC.len() + 8;

// How long one request may take.
const ANSWER_TIMEOUT: Duration = Duration::from_secs(2);

#[derive(Clone, Debug, PartialEq)]
pub struct Message {
    pub kind: u32,
    pub payload: String,
}

/// The bytes of one message.
pub fn frame(kind: u32, payload: &str) -> Vec<u8> {
    let length = u32::try_from(payload.len()).unwrap_or(u32::MAX);
    [MAGIC, &length.to_ne_bytes(), &kind.to_ne_bytes(), payload.as_bytes()].concat()
}

/// Splits the messages out of the bytes read so far, keeping a partial one for the next read.
#[derive(Default)]
pub struct Frames(Vec<u8>);

impl Frames {
    pub fn push(&mut self, chunk: &[u8]) -> Result<Vec<Message>, String> {
        self.0.extend_from_slice(chunk);
        let mut messages = Vec::new();
        while let Some(message) = self.next()? {
            messages.push(message);
        }
        Ok(messages)
    }

    fn next(&mut self) -> Result<Option<Message>, String> {
        if self.0.len() < HEADER {
            return Ok(None);
        }
        if !self.0.starts_with(MAGIC) {
            return Err("bad message: no i3-ipc header".to_owned());
        }
        let word = |at: usize| u32::from_ne_bytes([0, 1, 2, 3].map(|i| self.0[at + i]));
        let (length, kind) = (word(MAGIC.len()) as usize, word(MAGIC.len() + 4));
        if self.0.len() < HEADER + length {
            return Ok(None);
        }
        let rest = self.0.split_off(HEADER + length);
        let payload = String::from_utf8_lossy(&self.0[HEADER..]).into_owned();
        self.0 = rest;
        Ok(Some(Message { kind, payload }))
    }
}

/// A connection to Sway, read a batch of messages at a time.
pub struct Connection {
    socket: gio::SocketConnection,
    frames: Frames,
}

impl Connection {
    pub async fn open(path: &str) -> Result<Self, String> {
        let address = gio::UnixSocketAddress::new(std::path::Path::new(path));
        let socket = gio::SocketClient::new()
            .connect_future(&address)
            .await
            .map_err(|e| format!("can't connect to {path}: {e}"))?;
        Ok(Self { socket, frames: Frames::default() })
    }

    pub async fn send(&self, kind: u32, payload: &str) -> Result<(), String> {
        self.socket
            .output_stream()
            .write_all_future(frame(kind, payload), glib::Priority::DEFAULT)
            .await
            .map(|_| ())
            .map_err(|(_, e)| e.to_string())
    }

    /// The next messages: at least one, or why there are none (Sway closed the connection).
    pub async fn read(&mut self) -> Result<Vec<Message>, String> {
        let input = self.socket.input_stream();
        loop {
            let chunk = input
                .read_bytes_future(64 * 1024, glib::Priority::DEFAULT)
                .await
                .map_err(|e| e.to_string())?;
            if chunk.is_empty() {
                return Err("sway closed the connection".to_owned());
            }
            let messages = self.frames.push(&chunk)?;
            if !messages.is_empty() {
                return Ok(messages);
            }
        }
    }
}

/// Sends each request in turn on one connection of its own and returns the replies. Sway's IPC
/// socket has a small listen backlog, so connections at once can be refused while it's busy.
pub async fn ask(path: &str, requests: &[(u32, &str)]) -> Result<Vec<String>, String> {
    let exchange = async {
        let mut connection = Connection::open(path).await?;
        let mut replies = Vec::new();
        for (kind, payload) in requests {
            connection.send(*kind, payload).await?;
            // Unsubscribed, the connection gets only the one reply.
            replies.push(connection.read().await?.swap_remove(0).payload);
        }
        Ok(replies)
    };
    within(ANSWER_TIMEOUT, exchange).await
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn frames_split_whole_messages_and_keep_the_rest() {
        let bytes = [frame(GET_TREE, "{}"), frame(MODE_EVENT, "{\"change\":\"resize\"}")].concat();
        let mut frames = Frames::default();
        assert_eq!(frames.push(&bytes[..5]), Ok(vec![]));
        let first = frames.push(&bytes[5..20]).expect("a message");
        assert_eq!(first, [Message { kind: GET_TREE, payload: "{}".into() }]);
        let second = frames.push(&bytes[20..]).expect("a message");
        assert_eq!(second[0].kind, MODE_EVENT);
        assert_eq!(second[0].payload, "{\"change\":\"resize\"}");
    }

    #[test]
    fn a_message_without_the_header_is_an_error() {
        assert!(Frames::default().push(b"not an i3 message").is_err());
    }
}
