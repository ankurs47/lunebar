// `svc.network` (services.md): NetworkManager's state, links and profiles in the `state` feed, the
// Wi-Fi networks in `networks` (scanning while read), the primary link's rates in `rates`.
// `available` comes from a watch on NetworkManager's name, so it belongs to no feed. The Wi-Fi radio
// is a writable field; scanning, joining and (de)activating are async methods whose Promise
// settles when NetworkManager has done it.
use std::cell::RefCell;
use std::rc::{Rc, Weak};

use super::feeds::Feeds;
use super::published::Published;
use super::setter::{Done, Setter};
use super::table::{Field, ItemMethod, Kind, Table};
use super::{AsyncResult, Service};
use crate::engine::{HostError, Value};
use crate::network::{Backend, Follow, Link, Network, Profile, Request, Snapshot};

static TABLE: Table = Table {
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
    methods: &[],
    item_methods: &[],
    item_writes: &[],
    async_methods: &["scan"],
    async_item_methods: &[
        ItemMethod { list: "networks", name: "join", method: "join_network" },
        ItemMethod { list: "links", name: "deactivate", method: "deactivate_link" },
        ItemMethod { list: "connections", name: "activate", method: "activate_profile" },
        ItemMethod { list: "connections", name: "deactivate", method: "deactivate_profile" },
    ],
};

pub struct NetworkService {
    backend: RefCell<Rc<dyn Backend>>,
    published: Rc<Published>,
    feeds: Rc<Feeds>,
    setter: Rc<Setter<()>>,
}

impl NetworkService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let service = Rc::new_cyclic(|weak: &Weak<Self>| Self {
            published: Published::new(&TABLE, values(&Snapshot::default())),
            feeds: Feeds::new(TABLE.feeds()),
            setter: Setter::new(sender(weak.clone())),
            backend: RefCell::new(backend.clone()),
        });
        let weak = Rc::downgrade(&service);
        service.feeds.listen(move |_, _| {
            if let Some(s) = weak.upgrade() {
                s.follow();
            }
        });
        service.use_backend(backend);
        service
    }

    /// Swaps the backend: tests fake NetworkManager with it.
    pub fn use_backend(self: &Rc<Self>, backend: Rc<dyn Backend>) {
        let weak = Rc::downgrade(self);
        backend.listen(Rc::new(move || {
            if let Some(s) = weak.upgrade() {
                s.republish();
            }
        }));
        let old = self.backend.replace(backend);
        old.follow(Follow::default());
        self.follow();
        self.republish();
    }

    fn backend(&self) -> Rc<dyn Backend> {
        self.backend.borrow().clone()
    }

    fn follow(&self) {
        let running = |feed| self.feeds.running(feed);
        let follow = Follow {
            state: running("state"),
            networks: running("networks"),
            rates: running("rates"),
        };
        self.backend().follow(follow);
    }

    fn republish(&self) {
        self.published.publish(values(&self.backend().snapshot()));
    }

    // The request an async method makes, and the feed whose confirmation it needs.
    fn request(method: &str, args: &[Value]) -> Result<(Request, &'static str), HostError> {
        let id = |i: usize| -> Result<String, HostError> {
            args.get(i).and_then(Value::as_str).map(str::to_owned).ok_or_else(|| {
                HostError::invalid(format!("network: {method}: argument {} must be an id", i + 1))
            })
        };
        Ok(match method {
            "scan" => (Request::Scan, "networks"),
            "join_network" => {
                let password = args.get(1).map(|o| o.get("password")).and_then(Value::as_str);
                let request = Request::Join { ssid: id(0)?, password: password.map(str::to_owned) };
                (request, "networks")
            }
            "deactivate_link" => (Request::Deactivate(id(0)?), "state"),
            "activate_profile" => (Request::Activate(id(0)?), "state"),
            "deactivate_profile" => (Request::DeactivateProfile(id(0)?), "state"),
            _ => return Err(HostError::invalid(format!("network: no method '{method}'"))),
        })
    }
}

impl Service for NetworkService {
    fn published(&self) -> &Rc<Published> {
        &self.published
    }

    fn call(&self, method: &str, _: &[Value]) -> Result<Value, HostError> {
        Err(HostError::invalid(format!("network: no method '{method}'")))
    }

    fn call_async(&self, method: &str, args: &[Value]) -> AsyncResult {
        let (request, feed) = match Self::request(method, args) {
            Ok(r) => r,
            Err(e) => return Box::pin(std::future::ready(Err(e))),
        };
        // Held for the call's whole life (a join waits up to a minute), then the feed lingers as
        // after any reader; a cancelled call drops it with the future.
        let lease = self.feeds.acquire(feed);
        let outcome = self.backend().send(request);
        let action = action(method);
        Box::pin(async move {
            let result = outcome.await;
            drop(lease);
            result.map(|()| Value::Null).map_err(|e| HostError::action_failed("network", action, e))
        })
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(&self.feeds)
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
        self.feeds.touch("state");
        let current = self.backend().snapshot().wifi_enabled;
        self.setter.write((), on.into(), &current.into());
        Ok(())
    }
}

// What an error names the method as: `join` rather than `join_network`.
fn action(method: &str) -> &'static str {
    match method {
        "scan" => "scan",
        "join_network" => "join",
        "activate_profile" => "activate",
        _ => "deactivate",
    }
}

// The setter's sender: the radio, through the current backend.
fn sender(weak: Weak<NetworkService>) -> impl Fn(&(), &Value, Done) {
    move |_, value, done| {
        let Some(service) = weak.upgrade() else { return done() };
        let outcome = service.backend().send(Request::SetWifi(value.as_bool().unwrap_or(true)));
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
        optional(s.primary.as_deref()),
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
        ("device", optional(l.device.as_deref())),
        ("strength", l.strength.into()),
        ("addresses", strings(&l.addresses)),
        ("gateway", optional(l.gateway.as_deref())),
        ("dns", strings(&l.dns)),
        ("hw_address", optional(l.hw_address.as_deref())),
    ])
}

fn network(n: &Network) -> Value {
    Value::object([
        ("id", n.ssid.as_str().into()),
        ("ssid", n.ssid.as_str().into()),
        ("strength", n.strength.into()),
        ("security", n.security.into()),
        ("band", optional(n.band)),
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

fn optional(s: Option<&str>) -> Value {
    s.map_or(Value::Null, Value::from)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::network::fake::Fake;
    use crate::testing::on_main_context;

    fn snapshot() -> Snapshot {
        let network = |ssid: &str, security, known, active| Network {
            ssid: ssid.into(),
            strength: 60.0,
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
                strength: 60.0,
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
        fake.set(snapshot());
        let service = NetworkService::new(fake.clone());
        service.feeds.set_linger(std::time::Duration::ZERO);
        (service, fake)
    }

    #[test]
    fn the_backend_follows_each_feed() {
        let (service, fake) = faked();
        assert_eq!(fake.following(), Follow::default());
        let state = service.feeds.acquire("state");
        let rates = service.feeds.acquire("rates");
        assert_eq!(fake.following(), Follow { state: true, networks: false, rates: true });
        drop((state, rates));
        assert_eq!(fake.following(), Follow::default());
    }

    #[test]
    fn the_primary_link_and_networks_are_published_by_id() {
        let (service, _) = faked();
        let values = service.published.values();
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

    use futures_util::FutureExt;

    // The fake settles at once, so its futures are ready when first polled.
    fn settled(future: AsyncResult) -> Result<Value, HostError> {
        future.now_or_never().expect("settled at once")
    }
}
