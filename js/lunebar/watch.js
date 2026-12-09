// `bar.watch.file` (api.md, "Processes, sockets and files"): a signal of a file's contents, read
// on the thread pool while something reads the signal, and again after each save. A read that
// fails keeps the last value and is logged once per run of failures.
import { argument, argument_error, check_options } from './arguments.js';
import { one_of, string } from './checks.js';
import { request, subscribe } from './host.js';
import { current_owner } from './owner.js';
import { info, resolve as resolve_path } from './paths.js';
import { pick_error } from './pick.js';
import { is_abort, report } from './report.js';
import { Source } from './source.js';

const OPTIONS = { format: one_of('text', 'lines', 'json'), pick: string };

/**
 * `bar.watch.file(path, { format, pick })`: `null` while the file doesn't exist.
 *
 * @param {string} path absolute, `~/...`, or relative to the config folder
 * @param {{ format?: 'text' | 'lines' | 'json', pick?: string }} [opts] `pick` (a jq program)
 *   needs `format: 'json'`
 */
export function file(path, opts = {}) {
    argument('bar.watch.file', string, path, 'the path');
    const { format = 'text', pick } = check_options('bar.watch.file', OPTIONS, opts);
    if (pick !== undefined && format !== 'json') {
        throw argument_error('bar.watch.file', "pick needs format: 'json'");
    }
    const full = resolve(path);
    const site = new Error();
    return new Source({ start: (set) => new Reader(full, format, pick, site, set).start() });
}

/** @param {string} path */
function resolve(path) {
    return resolve_path(info.config_dir, path);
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
        this.set(text === null ? null : this.parse(text));
        this.failing = false;
    }

    /** @param {string} text */
    parse(text) {
        if (this.format === 'json') return JSON.parse(text);
        if (this.format !== 'lines') return text;
        const body = text.endsWith('\n') ? text.slice(0, -1) : text;
        return body === '' ? [] : body.split('\n');
    }

    /** @param {unknown} e */
    failed(e) {
        if (is_abort(e)) return;
        if (!this.failing) report(e, `watch.file('${this.path}')`);
        this.failing = true;
    }
}
