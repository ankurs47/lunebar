// The flush (api.md, "Reactivity"). Sets outside a flush open one alien-signals batch, ended on
// the main loop just before GTK draws: everything set in one callback lands in one flush and one
// frame, and a set never runs effects inside `set`. A set during the flush (a prop's apply:
// `w.each` setting its rows' items) opens the next batch, so it runs no effects either; the
// effects it queues run in this flush, whose loop takes everything queued until it's empty.
import { callback, host } from './host.js';
import { endBatch, startBatch } from './vendor/alien-signals/index.mjs';

let open = false;

const on_idle = callback(() => flush());

/** Called before every set: batches it into the coming flush. */
export function open_batch() {
    if (open) return;
    open = true;
    startBatch();
    host.idle('before_draw', on_idle);
}

/** Runs the queued effects, and those they queue, until nothing is left. */
export function flush() {
    if (!open) return;
    open = false;
    endBatch();
}
