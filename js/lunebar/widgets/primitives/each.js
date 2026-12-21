// `w.each` (widgets.md): one row per list item, matched by key, so a replaced list builds only rows
// whose key is new, drops those whose key is gone and moves the rest. A plain object item reaches
// its row as its fields (`n.title`, a signal updated when the item under its key changes), with
// the item's signal second; a number as its signal; a live item (a service's GObject, whose fields
// are already signals) and a string as they are.

import { report_at } from '../../core/site.js';
import { is_plain_object } from '../../core/util.js';
import { Owner } from '../../reactive/owner.js';
import { State } from '../../reactive/signal.js';
import { call } from '../../reactive/task.js';
import { callback } from '../../validate/checks.js';
import { bind_prop } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { fields } from '../runtime/fields.js';
import { as_children, fill } from '../runtime/mount.js';
import { fixed, value } from '../runtime/props.js';
import { built_into, Range } from '../runtime/range.js';

/** @type {import('../runtime/props.js').Check} */
export const list = (v) => (Array.isArray(v) ? null : 'a list');

/** @type {import('../runtime/props.js').Check} */
export const key_check = (v) =>
    typeof v === 'string' || typeof v === 'function' ? null : 'a field name or a function';

/**
 * A plain item's fields as signals; an array's elements as a list of them, so a row can take it
 * apart (`([caption, value]) => ...`) and still follow the item under its key.
 *
 * @param {State} signal
 * @param {unknown} item
 */
function fields_of(signal, item) {
    const all = fields(signal);
    return Array.isArray(item) ? item.map((_, i) => all[String(i)]) : all;
}

/** `w.each(items, row, { key })`. */
export const each = define({
    type: 'each',
    content: ['items', 'row'],
    structure: true,
    props: { items: value(list), key: fixed(key_check), row: fixed(callback) },
    build(bp, mount, range) {
        const rows = new Rows(bp, mount, built_into(range));
        bind_prop(bp, 'items', mount, (items) => rows.update(items), []);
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
     * @param {import('../runtime/blueprint.js').Blueprint} bp
     * @param {import('../runtime/mount.js').Mount} mount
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
        for (const [index, item] of items.entries()) {
            const key = this.key_of(item, index);
            if (next.has(key)) {
                report_at(this.bp.site, `w.each: two items have the key ${String(key)}`, 'w.each');
                continue;
            }
            next.set(key, this.keep_or_make(key, item));
        }
        const gone = [...this.rows].filter(([key]) => !next.has(key)).map(([, row]) => row);
        this.rows = next;
        // Out of the container before freed: a grid lays its cells out again on each removal, and
        // a row of several cells would have the others freed under it.
        this.range.set_parts([...next.values()].map((r) => r.range));
        for (const row of gone) row.owner.dispose();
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
        // Kept by index, a number's row is reused for the next value at its place.
        const plain = is_plain_object(item);
        const tuple = Array.isArray(item);
        const signal =
            plain || tuple || typeof item === 'number' ? owner.run(() => new State(item)) : null;
        const range = new Range(this.range.host);
        const row = /** @type {Function} */ (this.bp.props.row);
        const args = !signal
            ? [item]
            : plain || tuple
              ? [fields_of(signal, item), signal]
              : [signal];
        const result = call(owner, 'w.each row', row, ...args);
        fill(range, as_children(result, 'w.each row'), this.mount.with_owner(owner));
        return { owner, range, item: signal };
    }

    /**
     * The item's key: what the `key` function returns, or its `key` field (`id` by default). A
     * string is its own key; a number, or a plain object without an `id`, is keyed by its index,
     * so a reused row updates in place.
     *
     * @param {unknown} item
     * @param {number} index
     */
    key_of(item, index) {
        const key =
            /** @type {string | ((item: unknown, index: number) => unknown) | undefined} */ (
                this.bp.props.key
            );
        if (typeof key === 'function') return key(item, index);
        if (typeof item === 'number') return Symbol.for(`w.each index ${index}`);
        if (item === null || typeof item !== 'object') return item;
        const k = /** @type {Record<string, unknown>} */ (item)[key ?? 'id'];
        if (k !== undefined) return k;
        if (key === undefined && (is_plain_object(item) || Array.isArray(item)))
            return Symbol.for(`w.each index ${index}`);
        this.warn_missing_key(key ?? 'id');
        return item;
    }

    /** @param {string} key */
    warn_missing_key(key) {
        if (this.warned_key) return;
        this.warned_key = true;
        const message = `w.each: an item has no '${key}'; give a key field or function`;
        report_at(this.bp.site, message, 'w.each');
    }
}
