// A Rust service's feed as the JS wrapper holds it (services.md, "Lifecycle"): while any derive or
// effect reads one of its fields, the runtime holds a lease on it, so the service runs the work;
// a read outside any computation runs it for one linger period. The readers are counted as a
// source's are, with source.js's `Readers`.
//
// The host is asked after the reader that read, in a microtask: a service may publish as its feed
// starts (backlights are read then), and that update can't be written inside the reader.
import { host } from './host.js';
import { Cell, WritableView } from './signal.js';
import { Readers } from './source.js';

export class Feed {
    /** The lease's handle while held; 0 when not. */
    lease = 0;
    /** Whether the readers want the lease: they may count out again before it's taken. */
    wanted = false;
    touch_queued = false;
    readers = new Readers(
        () => this.acquire(),
        () => this.release(),
    );

    /**
     * @param {string} service
     * @param {string} name
     */
    constructor(service, name) {
        this.service = service;
        this.name = name;
    }

    /** Counts the computation running now as a reader, or touches the feed outside one. */
    read() {
        if (!this.readers.read()) this.touch();
    }

    touch() {
        if (this.touch_queued) return;
        this.touch_queued = true;
        queueMicrotask(() => {
            this.touch_queued = false;
            host.service_touch(this.service, this.name);
        });
    }

    acquire() {
        this.wanted = true;
        queueMicrotask(() => {
            if (this.wanted && this.lease === 0) {
                this.lease = host.service_acquire(this.service, this.name);
            }
        });
    }

    release() {
        this.wanted = false;
        if (this.lease !== 0) host.free(this.lease);
        this.lease = 0;
    }
}

/** A service field's signal: reading it reads its feed, if it has one (not on always-on services). */
export class FeedCell extends Cell {
    /**
     * @param {unknown} init
     * @param {Feed | null} feed
     */
    constructor(init, feed) {
        super(init);
        this.feed = feed;
    }

    get() {
        this.feed?.read();
        return super.get();
    }

    peek() {
        this.feed?.touch();
        return super.peek();
    }
}

/**
 * A writable service field: `set(v)` asks the service, and the signal moves when the daemon
 * confirms (services.md, "Conventions"). A set to the value it has is ignored unless a write is
 * outstanding, which the service coalesces (a slider dragged back while one is in flight).
 * `update` and `toggle` are a WritableView's.
 *
 * @extends {WritableView<any, void>}
 */
export class WritableCell extends WritableView {
    /** The field as the daemon sets it. */
    #cell;
    /** Whether a value was asked for since the daemon's latest change. */
    #asked = false;

    /**
     * @param {unknown} init
     * @param {Feed | null} feed
     * @param {(value: unknown) => void} write
     */
    constructor(init, feed, write) {
        const cell = new FeedCell(init, feed);
        super(cell, (value) => {
            if (!this.#asked && Object.is(value, cell.peek())) return;
            this.#asked = true;
            write(value);
        });
        this.#cell = cell;
    }

    /** @param {unknown} value the daemon's */
    write(value) {
        this.#asked = false;
        this.#cell.write(value);
    }

    /** @param {unknown} neutral what a field still pending takes */
    settle(neutral) {
        this.#cell.settle(neutral);
    }
}
