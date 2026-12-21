// The dropdowns of every bar (dropdowns.md): one open at a time across all outputs, and opening one
// by its widget's name from config code (`bar.dropdown.open(name, { output })`). Each mounted
// anchor registers here; the anchor builds and shows the popover itself (widgets/dropdown.js).

import { report } from '../core/report.js';
import { did_you_mean } from '../core/util.js';
import { caps } from '../io/caps.js';
import { Derive, State } from '../reactive/signal.js';
import { argument, check_options } from '../validate/arguments.js';
import { string } from '../validate/checks.js';

/**
 * A mounted widget with a dropdown, as the registry drives it.
 *
 * @typedef {object} Entry
 * @property {string | null} name the widget's `name`; an unnamed one can't be opened by name
 * @property {string | null} output the connector of the bar it's on
 * @property {string | null} bar the bar's name
 * @property {() => void} open
 * @property {() => void} close
 */

/** @typedef {{ output?: string }} Target */

export class Dropdowns {
    /** @type {Entry[]} in the order they were mounted: bars in config order, then outputs */
    #entries = [];
    /** @type {Entry | null} */
    #open = null;
    /** @type {Set<string>} the hidden bars' keys, `main@DP-1` */
    #hidden = new Set();
    #current = new State(/** @type {string | null} */ (null));
    /** The open dropdown's name, or null: read-only. */
    current = new Derive(() => this.#current.get());

    /**
     * @param {() => string | null} focused_output the focused output's connector, or null when
     *   the compositor doesn't say: where a dropdown opens when no output is given
     */
    constructor(focused_output = () => null) {
        this.focused_output = focused_output;
    }

    /**
     * Adds a mounted anchor; returns a function that removes it. A second widget of the same
     * name on one bar is reported, and only the first opens by name.
     *
     * @param {Entry} entry
     */
    add(entry) {
        if (entry.name !== null && this.#entries.some((e) => same_place(e, entry))) {
            report(
                new Error(`two widgets named '${entry.name}' on bar '${entry.bar}' have dropdowns`),
                'the dropdowns',
            );
        }
        this.#entries.push(entry);
        return () => {
            this.#entries = this.#entries.filter((e) => e !== entry);
        };
    }

    /**
     * Called by an anchor as its dropdown opens: the open one closes first.
     *
     * @param {Entry} entry
     */
    opened(entry) {
        const previous = this.#open;
        this.#open = entry;
        if (previous && previous !== entry) previous.close();
        this.#current.set(entry.name);
    }

    /**
     * Called by an anchor as its dropdown closes.
     *
     * @param {Entry} entry
     */
    closed(entry) {
        if (this.#open !== entry) return;
        this.#open = null;
        this.#current.set(null);
    }

    /**
     * The bars hidden now, by key (`main@DP-1`): the open dropdown closes if it's on one, and
     * none on them opens.
     *
     * @param {string[]} keys
     */
    hide_bars(keys) {
        this.#hidden = new Set(keys);
        if (this.#open && this.#on_hidden_bar(this.#open)) this.#open.close();
    }

    /**
     * @param {string} name
     * @param {Target} [target]
     */
    open(name, target) {
        this.#open_entry(this.#find(name, target));
    }

    /**
     * Closes the dropdown `name` if it's open, or whichever is open when no name is given.
     *
     * @param {string} [name]
     * @param {Target} [target]
     */
    close(name, target) {
        if (name === undefined) {
            this.#open?.close();
            return;
        }
        const entry = this.#find(name, target);
        if (this.#open === entry) entry.close();
    }

    /**
     * @param {string} name
     * @param {Target} [target]
     */
    toggle(name, target) {
        const entry = this.#find(name, target);
        if (this.#open === entry) entry.close();
        else this.#open_entry(entry);
    }

    /** @param {Entry} entry */
    #open_entry(entry) {
        if (this.#on_hidden_bar(entry)) {
            throw new Error(
                `dropdown '${entry.name}' is on bar '${entry.bar}', hidden on ${entry.output}`,
            );
        }
        entry.open();
    }

    /** @param {Entry} entry */
    #on_hidden_bar(entry) {
        return this.#hidden.has(`${entry.bar}@${entry.output}`);
    }

    /**
     * The anchor named `name` on `target.output`; with no output given, the focused output's,
     * else the first bar's that has one, shown bars first.
     *
     * @param {string} name
     * @param {Target} [target]
     * @returns {Entry}
     */
    #find(name, { output } = {}) {
        const named = this.#entries.filter((e) => e.name === name);
        if (named.length === 0) throw new Error(this.#unknown(name));
        const pool = output === undefined ? named : named.filter((e) => e.output === output);
        if (pool.length === 0) {
            const on = [...new Set(named.map((e) => e.output))].join(', ');
            throw new Error(`no dropdown named '${name}' on output '${output}'; it's on ${on}`);
        }
        const shown = pool.filter((e) => !this.#on_hidden_bar(e));
        const candidates = shown.length > 0 ? shown : pool;
        const focused = output === undefined ? this.focused_output() : output;
        return candidates.find((e) => e.output === focused) ?? candidates[0];
    }

    /** @param {string} name */
    #unknown(name) {
        const names = [...new Set(this.#entries.flatMap((e) => (e.name ? [e.name] : [])))];
        const list = names.length > 0 ? names.join(', ') : 'none';
        return `no dropdown named '${name}'${did_you_mean(name, names)}; dropdowns: ${list}`;
    }
}

/**
 * @param {Entry} a
 * @param {Entry} b
 */
function same_place(a, b) {
    return a.name === b.name && a.bar === b.bar && a.output === b.output;
}

/**
 * The output of the compositor's focused workspace, or null when it has no workspaces.
 *
 * @returns {string | null}
 */
/** @type {() => string | null} */
let focused_output_of = () => null;

/**
 * Where a dropdown opens when no output is given; set by api.js, so this file needn't import the
 * services (which import the dropdowns).
 *
 * @param {() => string | null} fn
 */
export function set_focused_output(fn) {
    focused_output_of = fn;
}

function focused_output() {
    if (!caps.workspaces) return null;
    return focused_output_of();
}

/** Every bar's dropdowns. */
export const dropdowns = new Dropdowns(focused_output);

/**
 * `name` of `bar.dropdown.<call>`, checked.
 *
 * @param {string} call
 * @param {string} name
 * @returns {string}
 */
function named(call, name) {
    return argument(`bar.dropdown.${call}`, string, name);
}

/**
 * `options` of `bar.dropdown.<call>`, checked.
 *
 * @param {string} call
 * @param {Target} options
 * @returns {Target}
 */
function target(call, options) {
    return check_options(`bar.dropdown.${call}`, { output: string }, options);
}

/**
 * `bar.dropdown`: open, close and toggle a dropdown by its widget's name, and `current`, the open
 * one's name. The output defaults to the focused one, else the first bar's that has it.
 */
export const dropdown = Object.freeze({
    /**
     * @param {string} name
     * @param {Target} [options]
     */
    open: (name, options = {}) => dropdowns.open(named('open', name), target('open', options)),
    /**
     * @param {string} [name] the open one when not given
     * @param {Target} [options]
     */
    close: (name, options = {}) =>
        dropdowns.close(name === undefined ? name : named('close', name), target('close', options)),
    /**
     * @param {string} name
     * @param {Target} [options]
     */
    toggle: (name, options = {}) =>
        dropdowns.toggle(named('toggle', name), target('toggle', options)),
    current: dropdowns.current,
});
