// `bar.watch.file` (api.md, "Processes, sockets and files"): a signal of a file's contents, read
// on the thread pool while something reads the signal, and again after each save. A read that
// fails keeps the last value and is logged once per run of failures.
import { request, subscribe } from '../core/host.js';
import { is_abort, report } from '../core/report.js';
import { current_owner } from '../reactive/owner.js';
import { Source } from '../reactive/source.js';
import { pick_error } from './pick.js';
import { file_options, parse_contents } from './read.js';

/**
 * `bar.watch.file(path, { format, pick })`: `null` while the file doesn't exist.
 *
 * @param {string} path absolute, `~/...`, or relative to the config folder
 * @param {{ format?: 'text' | 'lines' | 'json', pick?: string }} [opts] `pick` (a jq program)
 *   needs `format: 'json'`
 */
export function file(path, opts = {}) {
    const { full, format, pick } = file_options('bar.watch.file', path, opts);
    const site = new Error();
    return new Source({ start: (set) => new Reader(full, format, pick, site, set).start() });
}

/** Reads one watched file into its signal while the signal is read; one read at a time. */
class Reader {
    reading = false;
    /** Whether the file changed during a read, which asks for another. */
    again = false;
    failing = false;

    /**
     * @param {string} path
     * @param {string} format
     * @param {string | undefined} pick
     * @param {Error} site where `watch.file` was called, for a pick that doesn't compile
     * @param {(value: any) => void} set
     */
    constructor(path, format, pick, site, set) {
        this.path = path;
        this.format = format;
        this.pick = pick ?? null;
        this.site = site;
        this.set = set;
        this.owner = current_owner();
    }

    // Under the source's owner, as it starts.
    start() {
        subscribe(current_owner(), 'watch_file', [this.path], () => this.read());
        this.read();
    }

    read() {
        if (this.reading) {
            this.again = true;
            return;
        }
        this.reading = true;
        request(this.owner, 'read_file', this.path, this.pick)
            .then((text) => this.loaded(text))
            .catch((e) => this.failed(pick_error(e, this.site)))
            .finally(() => {
                this.reading = false;
                if (this.again && !this.owner.disposed) {
                    this.again = false;
                    this.read();
                }
            });
    }

    /** @param {string | null} text */
    loaded(text) {
        this.set(text === null ? null : parse_contents(this.format, text));
        this.failing = false;
    }

    /** @param {unknown} e */
    failed(e) {
        if (is_abort(e)) return;
        if (!this.failing) report(e, `watch.file('${this.path}')`);
        this.failing = true;
    }
}
