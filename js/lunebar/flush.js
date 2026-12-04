// The flush (api.md, "Reactivity"). Sets outside a flush open one alien-signals batch, ended on
// the main loop just before GTK draws: everything set in one callback lands in one flush and one
// frame, and a set never runs effects inside `set`. A set during the flush (a prop's apply:
// `w.each` setting its rows' items) opens the next batch, so it runs no effects either; the
// effects it queues run in this flush, whose loop takes everything queued until it's empty.
import GLib from 'gi://GLib';
import { endBatch, startBatch } from './vendor/alien-signals/index.mjs';

// GDK_PRIORITY_REDRAW is G_PRIORITY_HIGH_IDLE + 20; the flush runs just before it.
const FLUSH_PRIORITY = GLib.PRIORITY_HIGH_IDLE + 19;

let open = false;

/** Called before every set: batches it into the coming flush. */
export function open_batch() {
    if (open) return;
    open = true;
    startBatch();
    GLib.idle_add(FLUSH_PRIORITY, () => {
        flush();
        return GLib.SOURCE_REMOVE;
    });
}

/** Runs the queued effects, and those they queue, until nothing is left. */
export function flush() {
    if (!open) return;
    open = false;
    endBatch();
}
