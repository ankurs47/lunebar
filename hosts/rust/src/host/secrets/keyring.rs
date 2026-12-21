// The keyring behind `bar.secret` and `lunebar secret` (api.md, "Secrets"): libsecret items with
// the attributes `{ application: 'lunebar', name }`.
use std::collections::HashMap;
use std::time::Duration;

use futures_util::future::LocalBoxFuture;
use gtk::{gio, glib};
use libsecret::{Schema, SchemaAttributeType, SchemaFlags};

/// Long enough to type a password into the keyring's unlock prompt.
const LOOKUP_TIMEOUT: Duration = Duration::from_secs(120);

/// Where `bar.secret` looks first; a test gives a fake or none.
pub trait Keyring {
    /// `name`'s secret, `None` when it has none, or why the keyring couldn't be asked.
    fn lookup(&self, name: &str) -> LocalBoxFuture<'static, Result<Option<String>, String>>;
}

/// The session's Secret Service, through libsecret.
pub struct SecretService;

impl Keyring for SecretService {
    fn lookup(&self, name: &str) -> LocalBoxFuture<'static, Result<Option<String>, String>> {
        let name = name.to_owned();
        Box::pin(async move {
            let schema = schema();
            let lookup = libsecret::password_lookup_future(Some(&schema), attributes(&name));
            match glib::future_with_timeout(LOOKUP_TIMEOUT, lookup).await {
                Ok(found) => found.map(|s| s.map(String::from)).map_err(|e| e.to_string()),
                Err(_) => Err(format!("no answer in {} s", LOOKUP_TIMEOUT.as_secs())),
            }
        })
    }
}

/// Stores `secret` as `name`'s, replacing any; for `lunebar secret set`, outside the bar.
pub fn store(name: &str, secret: &str) -> Result<(), glib::Error> {
    libsecret::password_store_sync(
        Some(&schema()),
        attributes(name),
        Some(libsecret::COLLECTION_DEFAULT),
        &format!("Lunebar: {name}"),
        secret,
        gio::Cancellable::NONE,
    )
}

/// Removes `name`'s secret, if any; for `lunebar secret clear`, outside the bar.
pub fn clear(name: &str) -> Result<(), glib::Error> {
    libsecret::password_clear_sync(Some(&schema()), attributes(name), gio::Cancellable::NONE)
}

// Matches by attributes alone, so `secret-tool store application lunebar name <name>` works too.
fn schema() -> Schema {
    let attributes = HashMap::from([
        ("application", SchemaAttributeType::String),
        ("name", SchemaAttributeType::String),
    ]);
    Schema::new("org.lunebar.Secret", SchemaFlags::DONT_MATCH_NAME, attributes)
}

fn attributes(name: &str) -> HashMap<&str, &str> {
    HashMap::from([("application", "lunebar"), ("name", name)])
}
