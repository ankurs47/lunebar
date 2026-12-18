// `svc.network` (services.md): NetworkManager's state, links and profiles in the `state` feed, the
// Wi-Fi networks in `networks` (scanning while read), the primary link's rates in `rates`.
// `available` comes from a watch on NetworkManager's name, so it belongs to no feed. The Wi-Fi radio
// is a writable field; scanning, joining and (de)activating are async methods whose Promise
// settles when NetworkManager has done it.
use std::rc::{Rc, Weak};

use super::backed::Backed;
use super::feeds::Feeds;
use super::published::Published;
use super::setter::{Done, Setter};
use super::table::{Field, ItemMethod, Kind, Table};
use super::{AsyncResult, Service, failed, id_arg};
use crate::engine::{HostError, Value};
use crate::network::{Backend, Follow, Link, Network, Profile, Request, Snapshot};

static TABLE: Table = Table {
    name: "network",
    fields: &[
        Field::new("available", Kind::Value),
        Field::new("state", Kind::Value).feed("state"),
        Field::new("connectivity", Kind::Value).feed("state"),
        Field::new("links", Kind::List).feed("state"),
        Field::new("primary", Kind::Item("links")).feed("state"),
        Field::new("has_wifi", Kind::Value).feed("state"),
        Field::new("wifi_enabled", Kind::Value).feed("state").writable(),
        Field::new("connections", Kind::List).feed("state"),
        Field::new("networks", Kind::List).feed("networks"),
        Field::new("rx_rate", Kind::Value).feed("rates"),
        Field::new("tx_rate", Kind::Value).feed("rates"),
    ],
    async_methods: &["scan"],
    async_item_methods: &[
        ItemMethod { list: "networks", name: "join", method: "join_network" },
        ItemMethod { list: "networks", name: "forget", method: "forget_network" },
        ItemMethod { list: "links", name: "deactivate", method: "deactivate_link" },
        ItemMethod { list: "connections", name: "activate", method: "activate_profile" },
        ItemMethod { list: "connections", name: "deactivate", method: "deactivate_profile" },
    ],
    ..Table::NONE
};

pub struct NetworkService {
    backed: Rc<Backed<dyn Backend>>,
    setter: Rc<Setter<()>>,
}

impl NetworkService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        Rc::new_cyclic(|weak: &Weak<Self>| Self {
            backed: Backed::new(&TABLE, backend, follow, values),
            setter: Setter::new(sender(weak.clone())),
        })
    }

    /// Swaps the backend: tests fake NetworkManager with it.
    pub fn use_backend(&self, backend: Rc<dyn Backend>) {
        self.backed.use_backend(backend);
    }

    // The request an async method makes, and the feed whose confirmation it needs.
    fn request(method: &str, args: &[Value]) -> Result<(Request, &'static str), HostError> {
        let id = |i| id_arg("network", method, args, i).map(str::to_owned);
        Ok(match method {
            "scan" => (Request::Scan, "networks"),
            "join_network" => {
                let password = args.get(1).map(|o| o.get("password")).and_then(Value::as_str);
                let request = Request::Join { ssid: id(0)?, password: password.map(str::to_owned) };
                (request, "networks")
            }
            "forget_network" => (Request::Forget(id(0)?), "networks"),
            "deactivate_link" => (Request::Deactivate(id(0)?), "state"),
            "activate_profile" => (Request::Activate(id(0)?), "state"),
            "deactivate_profile" => (Request::DeactivateProfile(id(0)?), "state"),
            _ => return Err(HostError::invalid(format!("network: no method '{method}'"))),
        })
    }
}

impl Service for NetworkService {
    fn published(&self) -> &Rc<Published> {
        self.backed.published()
    }

    fn call_async(&self, method: &str, args: &[Value]) -> AsyncResult {
        let (request, feed) = match Self::request(method, args) {
            Ok(r) => r,
            Err(e) => return failed(e),
        };
        // Held for the call's whole life (a join waits up to a minute), then the feed lingers as
        // after any reader; a cancelled call drops it with the future.
        let lease = self.backed.feeds().acquire(feed);
        let outcome = self.backed.backend().send(request);
        let action = action(method);
        Box::pin(async move {
            let result = outcome.await;
            drop(lease);
            result
                .map(|()| Value::Null)
                .map_err(|e| crate::services::action_failed("network", action, e))
        })
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(self.backed.feeds())
    }

    fn write(
        &self,
        list: Option<&str>,
        _: &Value,
        field: &str,
        value: &Value,
    ) -> Result<(), HostError> {
        if list.is_some() || field != "wifi_enabled" {
            return Err(HostError::invalid(format!("network: {field} isn't writable")));
        }
        let on = value
            .as_bool()
            .ok_or_else(|| HostError::invalid("network: wifi_enabled: true or false"))?;
        self.backed.feeds().touch("state");
        let current = self.backed.backend().snapshot().wifi_enabled;
        self.setter.write((), on.into(), &current.into());
        Ok(())
    }
}

fn follow(feeds: &Feeds) -> Follow {
    let running = |feed| feeds.running(feed);
    Follow { state: running("state"), networks: running("networks"), rates: running("rates") }
}

// What an error names the method as: `join` rather than `join_network`.
fn action(method: &str) -> &'static str {
    match method {
        "scan" => "scan",
        "join_network" => "join",
        "forget_network" => "forget",
        "activate_profile" => "activate",
        _ => "deactivate",
    }
}

// The setter's sender: the radio, through the current backend.
fn sender(weak: Weak<NetworkService>) -> impl Fn(&(), &Value, Done) {
    move |_, value, done| {
        let Some(service) = weak.upgrade() else { return done() };
        let outcome =
            service.backed.backend().send(Request::SetWifi(value.as_bool().unwrap_or(true)));
        gtk::glib::spawn_future_local(async move {
            if let Err(e) = outcome.await {
                log::warn!(target: "network", "can't switch Wi-Fi: {e}");
            }
            done();
        });
    }
}

// The fields' values in the table's order.
fn values(s: &Snapshot) -> Vec<Value> {
    let list = |items: Vec<Value>| Value::Array(items);
    vec![
        s.available.into(),
        s.state.into(),
        s.connectivity.into(),
        list(s.links.iter().map(link).collect()),
        Value::from(s.primary.as_deref()),
        s.has_wifi.into(),
        s.wifi_enabled.into(),
        list(s.connections.iter().map(profile).collect()),
        list(s.networks.iter().map(network).collect()),
        s.rx_rate.into(),
        s.tx_rate.into(),
    ]
}

fn link(l: &Link) -> Value {
    let strings = |v: &[String]| Value::Array(v.iter().map(|s| s.as_str().into()).collect());
    Value::object([
        ("id", l.id.as_str().into()),
        ("kind", l.kind.into()),
        ("name", l.name.as_str().into()),
        ("device", Value::from(l.device.as_deref())),
        ("strength", l.strength.into()),
        ("addresses", strings(&l.addresses)),
        ("gateway", Value::from(l.gateway.as_deref())),
        ("dns", strings(&l.dns)),
        ("hw_address", Value::from(l.hw_address.as_deref())),
    ])
}

fn network(n: &Network) -> Value {
    Value::object([
        ("id", n.ssid.as_str().into()),
        ("ssid", n.ssid.as_str().into()),
        ("strength", n.strength.into()),
        ("security", n.security.into()),
        ("band", Value::from(n.band)),
        ("active", n.active.into()),
        ("known", n.known.into()),
    ])
}

fn profile(p: &Profile) -> Value {
    Value::object([
        ("id", p.id.as_str().into()),
        ("name", p.name.as_str().into()),
        ("kind", p.kind.into()),
        ("active", p.active.into()),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::network::fake::Fake;
    // The fake settles at once, so its futures are ready when first polled.
    use crate::testing::typedefs::assert_typedefs_match;
    use crate::testing::{on_main_context, settled};

    fn snapshot() -> Snapshot {
        let network = |ssid: &str, security, known, active| Network {
            ssid: ssid.into(),
            strength: Some(60.0),
            security,
            band: Some("5"),
            active,
            known,
        };
        Snapshot {
            available: true,
            state: "connected",
            primary: Some("/AC/1".into()),
            links: vec![Link {
                id: "/AC/1".into(),
                kind: "wifi",
                name: "Home".into(),
                device: Some("wlan0".into()),
                strength: Some(60.0),
                addresses: vec![],
                gateway: None,
                dns: vec![],
                hw_address: None,
            }],
            has_wifi: true,
            wifi_enabled: true,
            networks: vec![
                network("Home", "wpa2", true, true),
                network("Cafe", "wpa2", false, false),
            ],
            ..Snapshot::default()
        }
    }

    fn faked() -> (Rc<NetworkService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        let service = NetworkService::new(fake.clone());
        service.backed.feeds().set_linger(std::time::Duration::ZERO);
        fake.set(snapshot());
        (service, fake)
    }

    #[test]
    fn the_backend_follows_each_feed() {
        let (service, fake) = faked();
        assert_eq!(fake.following(), Follow::default());
        let state = service.backed.feeds().acquire("state");
        let rates = service.backed.feeds().acquire("rates");
        assert_eq!(fake.following(), Follow { state: true, networks: false, rates: true });
        drop((state, rates));
        assert_eq!(fake.following(), Follow::default());
    }

    #[test]
    fn the_primary_link_and_networks_are_published_by_id() {
        let (service, _) = faked();
        let values = service.backed.published().values();
        assert_eq!(*values.get("primary"), Value::from("/AC/1"));
        let Value::Array(networks) = values.get("networks") else { panic!("networks") };
        assert_eq!(*networks[0].get("id"), Value::from("Home"));
    }

    #[test]
    fn a_join_without_a_needed_password_rejects_with_the_reason() {
        on_main_context(|| {
            let (service, fake) = faked();
            let result = settled(service.call_async("join_network", &["Cafe".into()]));
            let error = result.expect_err("needs a password");
            assert_eq!(error.message, "network: join: needs a password");
            let ok = settled(service.call_async(
                "join_network",
                &["Cafe".into(), Value::object([("password", "pw".into())])],
            ));
            assert_eq!(ok, Ok(Value::Null));
            assert_eq!(fake.take_requests().len(), 2);
            assert!(settled(service.call_async("nope", &[])).is_err());
        });
    }

    #[test]
    fn forgetting_asks_by_ssid_and_rejects_a_network_not_saved() {
        on_main_context(|| {
            let (service, fake) = faked();
            let result = settled(service.call_async("forget_network", &["Cafe".into()]));
            assert_eq!(result.expect_err("not saved").message, "network: forget: not saved");
            assert_eq!(fake.take_requests(), [Request::Forget("Cafe".into())]);
        });
    }

    #[test]
    fn the_radio_is_written_through_the_setter() {
        on_main_context(|| {
            let (service, fake) = faked();
            service.write(None, &Value::Null, "wifi_enabled", &false.into()).expect("a write");
            gtk::glib::MainContext::default().iteration(false);
            assert_eq!(fake.take_requests(), [Request::SetWifi(false)]);
            assert!(service.write(None, &Value::Null, "wifi_enabled", &"off".into()).is_err());
            assert!(service.write(None, &Value::Null, "state", &"x".into()).is_err());
        });
    }

    #[test]
    fn the_svc_js_typedefs_name_what_it_publishes() {
        let (service, fake) = faked();
        let work = Profile { id: "u".into(), name: "Work".into(), kind: "vpn", active: false };
        fake.set(Snapshot { connections: vec![work], ..snapshot() });
        assert_typedefs_match(service.backed.published());
    }
}
