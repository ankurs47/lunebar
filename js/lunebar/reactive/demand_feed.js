// What a Rust service's feed (feed.js) and a custom service's (custom_service.js) have in common:
// the work runs while something reads what the feed fills, and a read outside any computation
// runs it for one linger period. The readers are counted as a source's are, with source.js's
// `Readers`.
//
// The feed is asked after the reader that read, in a microtask: a feed may publish as it starts
// (backlights are read then), and that update can't be written inside the reader.

export class DemandFeed {
    #touching = false;

    /**
     * @param {import('./source.js').Readers} readers the computations reading what the feed fills
     * @param {() => Promise<unknown> | void} run runs the feed for one linger period; a Promise
     *   it returns holds back further touches until it settles
     */
    constructor(readers, run) {
        this.readers = readers;
        this.run = run;
    }

    /** Counts the computation running now as a reader, or touches the feed outside one. */
    read() {
        if (!this.readers.read()) this.touch();
    }

    /** Runs the feed for one linger period, in a microtask; touches meanwhile are one. */
    touch() {
        if (this.#touching) return;
        this.#touching = true;
        queueMicrotask(() => {
            const done = () => (this.#touching = false);
            try {
                // A feed that never gets ready is its own problem, which it logs.
                Promise.resolve(this.run()).then(done, done);
            } catch (e) {
                done();
                throw e;
            }
        });
    }
}
