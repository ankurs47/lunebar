// Signal handlers on one object, disconnected when dropped.
use gtk::glib;
use gtk::glib::prelude::*;

pub struct Handlers<O: IsA<glib::Object>> {
    object: O,
    ids: Vec<glib::SignalHandlerId>,
}

impl<O: IsA<glib::Object>> Handlers<O> {
    pub fn new(object: &O, ids: Vec<glib::SignalHandlerId>) -> Self {
        Self { object: object.clone(), ids }
    }

    pub fn object(&self) -> &O {
        &self.object
    }

    /// Takes these handlers too, connected on the same object.
    pub fn add(&mut self, ids: impl IntoIterator<Item = glib::SignalHandlerId>) {
        self.ids.extend(ids);
    }

    /// Disconnects them now: before closing the object, so its own signals reach no one.
    pub fn disconnect(&mut self) {
        for id in self.ids.drain(..) {
            self.object.disconnect(id);
        }
    }
}

impl<O: IsA<glib::Object>> Drop for Handlers<O> {
    fn drop(&mut self) {
        self.disconnect();
    }
}

#[cfg(test)]
mod tests {
    use std::cell::Cell;
    use std::rc::Rc;

    use gtk::gio;
    use gtk::gio::prelude::*;

    use super::*;

    #[test]
    fn disconnecting_stops_the_handlers_and_dropping_after_is_fine() {
        let action = gio::SimpleAction::new("a", None);
        let calls = Rc::new(Cell::new(0));
        let counted = calls.clone();
        let id = action.connect_activate(move |_, _| counted.set(counted.get() + 1));
        let mut handlers = Handlers::new(&action, vec![id]);
        action.activate(None);
        handlers.disconnect();
        action.activate(None);
        drop(handlers);
        assert_eq!(calls.get(), 1);
    }

    #[test]
    fn dropping_disconnects() {
        let action = gio::SimpleAction::new("a", None);
        let calls = Rc::new(Cell::new(0));
        let counted = calls.clone();
        let id = action.connect_activate(move |_, _| counted.set(counted.get() + 1));
        drop(Handlers::new(&action, vec![id]));
        action.activate(None);
        assert_eq!(calls.get(), 0);
    }
}
