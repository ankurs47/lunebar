// `bar.watch.file` (api.md, "Processes, sockets and files"): a signal of a file's contents, read
// on the thread pool (Lunebar.WatchedFile) while something reads the signal, and again after each
// save. A read that fails keeps the last value and is logged once per run of failures.
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Lunebar from 'gi://Lunebar';
import { abortable } from './abortable.js';
import { current_owner, on_cleanup } from './owner.js';
import { pick_error } from './pick.js';
import { report } from './report.js';
import { Source } from './source.js';

const FORMATS = ['text', 'lines', 'json'];
const config_dir = Gio.File.new_for_path(Lunebar.Runtime.get_default().config_dir);

/**
 * `bar.watch.file(path, { format, pick })`: `null` while the file doesn't exist.
 *
 * @param {string} path absolute, `~/...`, or relative to the config folder
 * @param {{ format?: 'text' | 'lines' | 'json', pick?: string }} [opts] `pick` (a jq program)
 *   needs `format: 'json'`
 */
export function file(path, { format = 'text', pick } = {}) {
    if (!FORMATS.includes(format)) {
        throw new Error(`watch.file: format is one of ${FORMATS.map((f) => `'${f}'`).join(', ')}`);
    }
    if (pick !== undefined && format !== 'json') {
        throw new Error("watch.file: pick needs format: 'json'");
    }
    const full = resolve(path);
    const site = new Error();
    return new Source({ start: (set) => new Reader(full, format, pick, site, set).start() });
}

/** @param {string} path */
function resolve(path) {
    if (path === '~' || path.startsWith('~/')) return GLib.get_home_dir() + path.slice(1);
    return config_dir.resolve_relative_path(path).get_path() ?? path;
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
        const watched = Lunebar.WatchedFile.new(this.path);
        const id = watched.connect('changed', () => this.read());
        on_cleanup(() => {
            watched.disconnect(id);
            watched.close();
        });
        this.read();
    }

    read() {
        if (this.reading) {
            this.again = true;
            return;
        }
        this.reading = true;
        abortable((c) => Lunebar.WatchedFile.read(this.path, this.pick, c), this.owner)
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
        if (e instanceof Error && e.name === 'AbortError') return;
        if (!this.failing) report(e, `watch.file('${this.path}')`);
        this.failing = true;
    }
}
