// Fetching what the server has and storing it in the tables: whole lists when the connection
// becomes ready or starts following streams, single items on subscription events. Every callback
// checks it belongs to the current connection, so an old one's late answers change nothing.
use std::rc::Weak;

use libpulse_binding::callbacks::ListResult;
use libpulse_binding::context::introspect::{SinkInputInfo, SourceInfo, SourceOutputInfo};
use libpulse_binding::context::subscribe::{Facility, Operation};

use super::Pulse;
use crate::audio::convert::{self, Converted};
use crate::audio::{Device, Stream, Target};

/// One item an info callback brought.
pub(super) enum Entry {
    Sink(Converted<Device>),
    Source(Converted<Device>),
    Monitor,
    Stream(Converted<Stream>, u32),
    Recording(Converted<Stream>, u32),
}

impl Pulse {
    pub(super) fn fetch_all(&self) {
        self.fetch_server();
        self.fetch_devices();
        if self.follow.get().streams {
            self.fetch_streams();
        }
    }

    fn fetch_server(&self) {
        let Some((generation, i)) = self.introspect() else { return };
        let weak = self.weak.clone();
        i.get_server_info(move |info| {
            let Some(p) = weak.upgrade().filter(|p| p.is_current(generation)) else { return };
            let mut tables = p.tables.borrow_mut();
            tables.default_sink = info.default_sink_name.as_deref().map(str::to_owned);
            tables.default_source = info.default_source_name.as_deref().map(str::to_owned);
            drop(tables);
            p.notifier.notify();
        });
    }

    fn fetch_devices(&self) {
        let Some((generation, i)) = self.introspect() else { return };
        let mut batch = Batch::start(self, generation, Facility::Sink);
        i.get_sink_info_list(move |r| match r {
            ListResult::Item(info) => batch.add(info.index, Entry::Sink(convert::sink(info))),
            ListResult::End | ListResult::Error => batch.end(),
        });
        let mut batch = Batch::start(self, generation, Facility::Source);
        i.get_source_info_list(move |r| match r {
            ListResult::Item(info) => batch.add(info.index, source_entry(info)),
            ListResult::End | ListResult::Error => batch.end(),
        });
    }

    pub(super) fn fetch_streams(&self) {
        let Some((generation, i)) = self.introspect() else { return };
        let mut batch = Batch::start(self, generation, Facility::SinkInput);
        i.get_sink_input_info_list(move |r| match r {
            ListResult::Item(info) => batch.add(info.index, stream_entry(info)),
            ListResult::End | ListResult::Error => batch.end(),
        });
        let mut batch = Batch::start(self, generation, Facility::SourceOutput);
        i.get_source_output_info_list(move |r| match r {
            ListResult::Item(info) => batch.add(info.index, recording_entry(info)),
            ListResult::End | ListResult::Error => batch.end(),
        });
    }

    pub(super) fn event(
        &self,
        facility: Option<Facility>,
        operation: Option<Operation>,
        index: u32,
    ) {
        let Some(facility) = facility else { return };
        if facility == Facility::Server {
            return self.fetch_server();
        }
        if operation == Some(Operation::Removed) {
            self.remove(facility, index);
            return self.notifier.notify();
        }
        self.fetch_one(facility, index);
    }

    fn fetch_one(&self, facility: Facility, index: u32) {
        let Some((generation, i)) = self.introspect() else { return };
        let weak = self.weak.clone();
        let put = move |entry| {
            if let Some(p) = weak.upgrade().filter(|p| p.is_current(generation)) {
                p.put(index, entry);
                p.notifier.notify();
            }
        };
        match facility {
            Facility::Sink => drop(i.get_sink_info_by_index(index, move |r| {
                if let ListResult::Item(info) = r {
                    put(Entry::Sink(convert::sink(info)));
                }
            })),
            Facility::Source => drop(i.get_source_info_by_index(index, move |r| {
                if let ListResult::Item(info) = r {
                    put(source_entry(info));
                }
            })),
            Facility::SinkInput => drop(i.get_sink_input_info(index, move |r| {
                if let ListResult::Item(info) = r {
                    put(stream_entry(info));
                }
            })),
            Facility::SourceOutput => drop(i.get_source_output_info(index, move |r| {
                if let ListResult::Item(info) = r {
                    put(recording_entry(info));
                }
            })),
            _ => {}
        }
    }

    // Replaces the facility's table with what a list fetch found.
    fn replace(&self, facility: Facility, entries: Vec<(u32, Entry)>) {
        let indexes: Vec<u32> = {
            let t = self.tables.borrow();
            match facility {
                Facility::Sink => t.sinks.keys().copied().collect(),
                Facility::Source => t.sources.keys().chain(&t.monitors).copied().collect(),
                Facility::SinkInput => t.streams.keys().copied().collect(),
                Facility::SourceOutput => t.recordings.keys().copied().collect(),
                _ => Vec::new(),
            }
        };
        for index in indexes {
            self.remove(facility, index);
        }
        for (index, entry) in entries {
            self.put(index, entry);
        }
        self.notifier.notify();
    }

    fn put(&self, index: u32, entry: Entry) {
        let mut volumes = self.volumes.borrow_mut();
        let mut t = self.tables.borrow_mut();
        match entry {
            Entry::Sink(c) => {
                volumes.insert(Target::Sink(c.item.id.clone()), c.volumes);
                t.sinks.insert(index, c.item);
            }
            Entry::Source(c) => {
                volumes.insert(Target::Source(c.item.id.clone()), c.volumes);
                t.monitors.remove(&index);
                t.sources.insert(index, c.item);
            }
            Entry::Monitor => {
                t.monitors.insert(index);
            }
            Entry::Stream(c, at) => {
                volumes.insert(Target::Stream(index), c.volumes);
                t.streams.insert(index, (c.item, at));
            }
            Entry::Recording(c, at) => {
                volumes.insert(Target::Recording(index), c.volumes);
                t.recordings.insert(index, (c.item, at));
            }
        }
    }

    // Takes the item out of its table, with the channel volumes kept for it.
    fn remove(&self, facility: Facility, index: u32) {
        let mut t = self.tables.borrow_mut();
        let target = match facility {
            Facility::Sink => t.sinks.remove(&index).map(|d| Target::Sink(d.id)),
            Facility::Source => {
                t.monitors.remove(&index);
                t.sources.remove(&index).map(|d| Target::Source(d.id))
            }
            Facility::SinkInput => t.streams.remove(&index).map(|_| Target::Stream(index)),
            Facility::SourceOutput => t.recordings.remove(&index).map(|_| Target::Recording(index)),
            _ => None,
        };
        if let Some(target) = target {
            self.volumes.borrow_mut().remove(&target);
        }
    }

    // A list fetch ended: once none is left, the requests that waited go.
    fn loaded(&self) {
        let left = self.loading.get().saturating_sub(1);
        self.loading.set(left);
        if left == 0 && self.ready.get() {
            self.send_waiting();
        }
    }
}

/// A list fetch's items, stored together once the list ends.
struct Batch {
    pulse: Weak<Pulse>,
    generation: u64,
    facility: Facility,
    entries: Vec<(u32, Entry)>,
}

impl Batch {
    fn start(pulse: &Pulse, generation: u64, facility: Facility) -> Self {
        pulse.loading.set(pulse.loading.get() + 1);
        Self { pulse: pulse.weak.clone(), generation, facility, entries: Vec::new() }
    }

    fn add(&mut self, index: u32, entry: Entry) {
        self.entries.push((index, entry));
    }

    fn end(&mut self) {
        let Some(p) = self.pulse.upgrade().filter(|p| p.is_current(self.generation)) else {
            return;
        };
        p.replace(self.facility, std::mem::take(&mut self.entries));
        p.loaded();
    }
}

fn source_entry(info: &SourceInfo) -> Entry {
    match info.monitor_of_sink {
        Some(_) => Entry::Monitor,
        None => Entry::Source(convert::source(info)),
    }
}

fn stream_entry(info: &SinkInputInfo) -> Entry {
    Entry::Stream(convert::sink_input(info), info.sink)
}

fn recording_entry(info: &SourceOutputInfo) -> Entry {
    Entry::Recording(convert::source_output(info), info.source)
}
