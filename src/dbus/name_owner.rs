// Owning a bus name, until dropped.
use std::rc::Rc;

use gtk::gio;

/// Asks for a name and calls its function with whether it's held: `true` once acquired, `false`
/// when lost or never had (another process owns it).
pub struct NameOwner(Option<gio::OwnerId>);

impl NameOwner {
    pub fn new(connection: &gio::DBusConnection, name: &str, f: impl Fn(bool) + 'static) -> Self {
        let f = Rc::new(f);
        let lost = f.clone();
        let id = gio::bus_own_name_on_connection(
            connection,
            name,
            gio::BusNameOwnerFlags::NONE,
            move |_, _| f(true),
            move |_, _| lost(false),
        );
        Self(Some(id))
    }
}

impl Drop for NameOwner {
    fn drop(&mut self) {
        if let Some(id) = self.0.take() {
            gio::bus_unown_name(id);
        }
    }
}

#[cfg(test)]
mod tests {
    use std::cell::Cell;

    use gtk::glib;

    use super::*;
    use crate::host::fake_bus::PrivateBus;
    use crate::testing::{connect, on_main_context, run_until};

    const NAME: &str = "org.lunebar.Owned";

    fn owner(bus: &PrivateBus) -> (NameOwner, Rc<Cell<Option<bool>>>) {
        let held = Rc::new(Cell::new(None));
        let seen = held.clone();
        (NameOwner::new(&connect(bus), NAME, move |h| seen.set(Some(h))), held)
    }

    #[test]
    fn the_second_asker_is_told_no_and_gets_it_once_the_first_drops() {
        on_main_context(|| {
            let context = glib::MainContext::default();
            let _owned = context.acquire().expect("the main context");
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let (first, first_held) = owner(&bus);
            assert!(run_until(|| first_held.get() == Some(true)), "the first holds it");
            let (_second, second_held) = owner(&bus);
            assert!(run_until(|| second_held.get() == Some(false)), "the second doesn't");
            drop(first);
            assert!(run_until(|| second_held.get() == Some(true)), "released on drop");
        });
    }
}
