// A Rust service's feed as the JS wrapper holds it (services.md, "Lifecycle"): while any derive or
// effect reads one of its fields, the runtime holds a lease on it, so the service runs the work;
// a read outside any computation runs it for one linger period. The readers are counted as
// source.js counts a source's, with a child effect per read.
import { host } from './host.js';
import { Cell } from './signal.js';
import { effect as alien_effect, getActiveSub } from './vendor/alien-signals/index.mjs';

export class Feed {
    readers = 0;
    /** The lease's handle while held; 0 when not. */
    lease = 0;
    stop_queued = false;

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
        if (getActiveSub() !== undefined) alien_effect(() => this.add_reader());
        else this.touch();
    }

    touch() {
        host.service_touch(this.service, this.name);
    }

    /** One more reader; returns what counts it out. */
    add_reader() {
        if (this.readers++ === 0 && this.lease === 0) {
            this.lease = /** @type {number} */ (host.service_acquire(this.service, this.name));
        }
        return () => {
            if (--this.readers > 0 || this.stop_queued) return;
            this.stop_queued = true;
            // A re-run disposes its children before it reads again, so wait for it to end.
            Promise.resolve().then(this.release_if_unread);
        };
    }

    release_if_unread = () => {
        this.stop_queued = false;
        if (this.readers > 0 || this.lease === 0) return;
        host.free(this.lease);
        this.lease = 0;
    };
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
 * confirms (services.md, "Conventions").
 */
export class WritableCell extends FeedCell {
    /**
     * @param {unknown} init
     * @param {Feed | null} feed
     * @param {(value: unknown) => void} write
     */
    constructor(init, feed, write) {
        super(init, feed);
        this.write_to_service = write;
    }

    /** @param {unknown} value */
    set(value) {
        this.write_to_service(value);
    }

    /** @param {(value: any) => unknown} fn */
    update(fn) {
        this.set(fn(this.peek()));
    }

    /** Asks the service to set a boolean field to its opposite. */
    toggle() {
        this.set(!this.peek());
    }
}
