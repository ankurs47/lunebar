// A built-in service as config code sees it (api.md, "Services in JS"): opened once per runtime
// and wrapped from its field table. Each field is a read-only signal fed by the service's pushed
// changes; a list is a signal of an array of live items, one object per `id`, whose fields are
// signals too; methods are forwarded. The subscription lives as long as the runtime.
import { callback, host } from './host.js';
import { Cell, Derive, Signal } from './signal.js';

/**
 * @typedef {{ name: string, kind: 'constant' | 'value' | 'list' | 'item', list: string | null }}
 *   FieldSpec
 * @typedef {{ list: string, name: string, method: string }} ItemMethodSpec
 * @typedef {{ fields: FieldSpec[], methods: string[], item_methods: ItemMethodSpec[] }} Table
 * @typedef {{ field: string, add: Record<string, unknown>[], update: Record<string, unknown>[],
 *   remove: unknown[], order: unknown[] | null }} ListChange
 */

/**
 * A live item of a service's list: `id` is a plain value, every other field a signal, and the
 * item's methods are its table's item methods (`workspace.focus()`). Not a plain object, so
 * `w.each` passes it to its row as it is.
 */
export class Item {
    /** @param {unknown} id */
    constructor(id) {
        this.id = id;
    }
}

/**
 * A live item's current values as a plain object, for a `format` function (`ws => ws.name`); the
 * fields read subscribe the computation running now.
 *
 * @param {object} item a service's live item, or a custom source's
 * @returns {Record<string, any>}
 */
export function plain(item) {
    return Object.fromEntries(
        Object.entries(item)
            .filter(([, v]) => typeof v !== 'function')
            .map(([k, v]) => [k, v instanceof Signal ? v.get() : v]),
    );
}

/** One list field: its signal of items, and the items by id. */
class List {
    /** @type {Map<unknown, Item>} */
    items = new Map();

    /**
     * @param {Record<string, unknown>[]} values
     * @param {(values: Record<string, unknown>) => Item} make
     */
    constructor(values, make) {
        this.make = make;
        for (const v of values) this.items.set(v.id, make(v));
        this.signal = new Cell([...this.items.values()]);
    }

    /** @param {ListChange} change */
    apply({ add, update, remove, order }) {
        for (const id of remove) this.items.delete(id);
        for (const v of add) this.items.set(v.id, this.make(v));
        for (const { id, ...fields } of update) {
            const item = /** @type {Record<string, any> | undefined} */ (this.items.get(id));
            for (const [k, v] of Object.entries(fields)) item?.[k]?.write(v);
        }
        if (order) {
            const items = order.map((id) => this.items.get(id));
            this.signal.write(items.filter((i) => i !== undefined));
        }
    }
}

/**
 * The service `name`, wrapped.
 *
 * @param {string} name
 * @returns {Record<string, any>}
 */
export function wrap(name) {
    /** @type {Map<string, Cell>} plain fields, and item fields' ids */
    const cells = new Map();
    /** @type {Map<string, List>} */
    const lists = new Map();
    const opened = host.service_open(
        name,
        // One update per snapshot, lists first: an item field may name an item it adds.
        callback((_, /** @type {{ lists: ListChange[], values: Record<string, unknown> }} */ u) => {
            for (const change of u.lists) lists.get(change.field)?.apply(change);
            for (const [k, v] of Object.entries(u.values)) cells.get(k)?.write(v);
        }),
    );
    const table = /** @type {Table} */ (opened.table);
    const call = (/** @type {string} */ method, /** @type {unknown[]} */ ...args) =>
        host.service_call(name, method, args);
    return Object.freeze(build(table, opened.values, call, cells, lists));
}

/**
 * The service object: each field by its kind, then the methods.
 *
 * @param {Table} table
 * @param {Record<string, any>} values
 * @param {(method: string, ...args: unknown[]) => unknown} call
 * @param {Map<string, Cell>} cells
 * @param {Map<string, List>} lists
 */
function build(table, values, call, cells, lists) {
    /** @type {Record<string, any>} */
    const service = {};
    const list_fields = table.fields.filter((f) => f.kind === 'list');
    for (const { name } of list_fields) {
        const methods = table.item_methods.filter((m) => m.list === name);
        const list = new List(values[name], (v) => make_item(v, methods, call));
        lists.set(name, list);
        service[name] = list.signal;
    }
    for (const { name, kind, list } of table.fields) {
        if (kind === 'constant') service[name] = values[name];
        else if (kind === 'value') service[name] = cell(cells, name, values[name]);
        else if (kind === 'item') {
            const id = cell(cells, name, values[name]);
            const of = /** @type {List} */ (lists.get(/** @type {string} */ (list)));
            service[name] = new Derive(() => {
                // Reads the list too, so an item added in the same change is found.
                of.signal.get();
                return of.items.get(id.get()) ?? null;
            });
        }
    }
    for (const method of table.methods) {
        service[method] = (/** @type {unknown[]} */ ...args) => call(method, ...args);
    }
    return service;
}

/**
 * @param {Map<string, Cell>} cells
 * @param {string} name
 * @param {unknown} init
 */
function cell(cells, name, init) {
    const c = new Cell(init);
    cells.set(name, c);
    return c;
}

/**
 * A live item from its first values: fields as signals, methods calling the service with its id.
 *
 * @param {Record<string, unknown>} values
 * @param {ItemMethodSpec[]} methods
 * @param {(method: string, ...args: unknown[]) => unknown} call
 */
function make_item({ id, ...fields }, methods, call) {
    const item = /** @type {Item & Record<string, any>} */ (new Item(id));
    for (const [k, v] of Object.entries(fields)) item[k] = new Cell(v);
    for (const { name, method } of methods) {
        item[name] = (/** @type {unknown[]} */ ...args) => call(method, id, ...args);
    }
    return Object.freeze(item);
}
