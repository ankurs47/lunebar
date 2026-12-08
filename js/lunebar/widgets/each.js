// `w.each` (widgets.md): one row per list item, matched by key, so a replaced list builds only rows
// whose key is new, drops those whose key is gone and moves the rest. A plain object item reaches
// its row as its fields (`n.title`, a signal updated when the item under its key changes), with
// the item's signal second; a live item (a service's GObject, whose fields are already signals)
// and a string or number are passed as they are.

import { callback } from '../checks.js';
import { is_plain_object } from '../config.js';
import { Owner } from '../owner.js';
import { report } from '../report.js';
import { State } from '../signal.js';
import { call } from '../task.js';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { fields } from './fields.js';
import { as_children, fill } from './mount.js';
import { fixed, value } from './props.js';
import { built_into, Range } from './range.js';
import { error_at } from './site.js';

/** @type {import('./props.js').Check} */
const list = (v) => (Array.isArray(v) ? null : 'a list');

/** @type {import('./props.js').Check} */
const key_check = (v) =>
    typeof v === 'string' || typeof v === 'function' ? null : 'a field name or a function';

/** `w.each(items, row, { key })`. */
export const each = define({
    type: 'each',
    content: ['items', 'row'],
    structure: true,
    props: { items: value(list), key: fixed(key_check), row: fixed(callback) },
    build(bp, mount, range) {
        const rows = new Rows(bp, mount, built_into(range));
        bind_prop(bp, 'items', mount, (items) => rows.update(items));
    },
});

/**
 * A built row: its owner, its widgets and, for a plain item, the signal it was given.
 *
 * @typedef {{ owner: Owner, range: Range, item: State | null }} Row
 */

/** The rows of one `w.each` in one mount, by key. */
class Rows {
    /** @type {Map<unknown, Row>} */
    rows = new Map();
    warned_key = false;

    /**
     * @param {import('./blueprint.js').Blueprint} bp
     * @param {import('./mount.js').Mount} mount
     * @param {Range} range
     */
    constructor(bp, mount, range) {
        this.bp = bp;
        this.mount = mount;
        this.range = range;
        // Rows outlive the binding's runs, so they belong to an owner of their own.
        this.owner = new Owner(mount.owner);
    }

    /** @param {unknown[]} items */
    update(items) {
        /** @type {Map<unknown, Row>} */
        const next = new Map();
        for (const item of items) {
            const key = this.key_of(item);
            if (next.has(key)) {
                report(
                    error_at(this.bp.site, `w.each: two items have the key ${String(key)}`),
                    'w.each',
                );
                continue;
            }
            next.set(key, this.keep_or_make(key, item));
        }
        for (const [key, row] of this.rows) if (!next.has(key)) row.owner.dispose();
        this.rows = next;
        this.range.set_parts([...next.values()].map((r) => r.range));
    }

    /**
     * @param {unknown} key
     * @param {unknown} item
     * @returns {Row}
     */
    keep_or_make(key, item) {
        const row = this.rows.get(key);
        if (!row) return this.make(item);
        row.item?.set(item);
        return row;
    }

    /**
     * @param {unknown} item
     * @returns {Row}
     */
    make(item) {
        const owner = new Owner(this.owner);
        const signal = is_plain_object(item) ? owner.run(() => new State(item)) : null;
        const range = new Range(this.range.host);
        const row = /** @type {Function} */ (this.bp.props.row);
        const args = signal ? [fields(signal), signal] : [item];
        const result = call(owner, 'w.each row', row, ...args);
        fill(range, as_children(result, 'w.each row'), this.mount.with_owner(owner));
        return { owner, range, item: signal };
    }

    /**
     * The item's key: its `key` field (`id` by default) or what the `key` function returns. A
     * string or number is its own key.
     *
     * @param {unknown} item
     */
    key_of(item) {
        const key = /** @type {string | ((item: unknown) => unknown)} */ (
            this.bp.props.key ?? 'id'
        );
        if (typeof key === 'function') return key(item);
        if (item === null || typeof item !== 'object') return item;
        const k = /** @type {Record<string, unknown>} */ (item)[key];
        if (k !== undefined) return k;
        this.warn_missing_key(key);
        return item;
    }

    /** @param {string} key */
    warn_missing_key(key) {
        if (this.warned_key) return;
        this.warned_key = true;
        report(
            error_at(this.bp.site, `w.each: an item has no '${key}'; give a key field or function`),
            'w.each',
        );
    }
}
