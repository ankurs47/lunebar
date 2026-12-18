// What a Rust service's feed (feed.js) and a custom service's (custom_service.js) have in common:
// the work runs while something reads what the feed fills, and a read outside any computation
// runs it for one linger period. The readers are counted as a source's are, with source.js's
// `Readers`.
//
// The feed is asked after the reader that read, in a microtask: a feed may publish as it starts
// (backlights are read then), and that update can't be written inside the reader.
import { Readers } from './source.js';

/** @abstract */
export class DemandFeed {
    /**
     * The computations reading what the feed fills, and the holds on it: the feed type's own,
     * which it sets as it is made.
     *
     * @type {Readers}
     */
    readers = /** @type {Readers} */ (/** @type {unknown} */ (null));
    #touch_queued = false;

    /** Counts the computation running now as a reader, or touches the feed outside one. */
    read() {
        if (!this.readers.read()) this.touch();
    }

    /** Runs the feed for one linger period, in a microtask; touches before it runs are one. */
    touch() {
        if (this.#touch_queued) return;
        this.#touch_queued = true;
        queueMicrotask(() => {
            this.#touch_queued = false;
            this.demand();
        });
    }

    /**
     * Runs the feed for one linger period.
     *
     * @abstract
     */
    demand() {
        throw new Error('demand() is the feed type’s');
    }
}
