// A built-in service as config code sees it (api.md, "Services in JS"): opened once per runtime
// and wrapped from its field table. Each field is a signal fed by the service's pushed changes; a
// list is a signal of an array of live items, one object per `id`, whose fields are signals too;
// methods are forwarded. A field the table marks writable is a writable signal. A field with a
// feed reads it (feed.js), so the service works only while something reads what it fills. The
// subscription lives as long as the runtime.

import { host, request, subscribe } from '../core/host.js';
import { TABLES } from '../generated/service_tables.js';
import { Feed, FeedCell, WritableCell } from '../reactive/feed.js';
import { current_owner, root } from '../reactive/owner.js';
import { Cell, Derive, PENDING, value_of } from '../reactive/signal.js';
import { check_options } from '../validate/arguments.js';
import { string } from '../validate/checks.js';

/**
 * @typedef {{ name: string, kind: 'constant' | 'value' | 'list' | 'item' | 'record',
 *   list: string | null,
 *   feed: string | null, writable: boolean }} FieldSpec
 * @typedef {{ list: string, name: string, method: string }} ItemMethodSpec
 * @typedef {{ list: string, name: string }} ItemWriteSpec
 * @typedef {{ method: string, api: string, strings: string[] }} MethodOptionsSpec the options a
 *   method takes last: what it is called in messages, and the names of its string options
 * @typedef {{ fields: FieldSpec[], methods: string[], item_methods: ItemMethodSpec[],
 *   item_writes: ItemWriteSpec[], async_methods: string[],
 *   async_item_methods: ItemMethodSpec[], holds: string[],
 *   method_options: MethodOptionsSpec[] }} Table
 * @typedef {{ writes: string[], methods: ItemMethodSpec[], async_methods: ItemMethodSpec[] }}
 *   ListSpecs what a list's items have: writable fields, and methods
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
            .map(([k, v]) => [k, value_of(v)]),
    );
}

/** @typedef {Cell | WritableCell} Field a service field's signal, as the daemon's updates write it */

/**
 * What building a service needs: its name and table, its feeds by name, and the cells that its
 * pushed changes write.
 */
class Wrapper {
    /** @type {Map<string, { write: (value: any) => void }>} plain fields, item fields' ids, records */
    cells = new Map();
    /** @type {Map<string, List>} */
    lists = new Map();
    /** @type {Map<string, Feed>} */
    feeds = new Map();
    /** @type {Map<string, ListSpecs>} */
    lists_specs = new Map();
    /** @type {[Field, unknown][]} the cells made pending, with their neutral values */
    unsettled = [];

    /**
     * @param {string} name
     * @param {Table} table
     * @param {boolean} ready whether the service published a snapshot yet
     */
    constructor(name, table, ready) {
        this.name = name;
        this.table = table;
        this.ready = ready;
    }

    /**
     * Ends the pending of the fields the first snapshot didn't change: they take their neutral
     * values.
     */
    settle() {
        this.ready = true;
        for (const [cell, neutral] of this.unsettled) {
            cell.settle(neutral);
        }
        this.unsettled = [];
    }

    /**
     * The table's writable fields and methods of `list`'s items, picked out once per list.
     *
     * @param {string} list
     * @returns {ListSpecs}
     */
    for_list(list) {
        let specs = this.lists_specs.get(list);
        if (!specs) {
            const of_list = (/** @type {{ list: string }} */ s) => s.list === list;
            specs = {
                writes: this.table.item_writes.filter(of_list).map((w) => w.name),
                methods: this.table.item_methods.filter(of_list),
                async_methods: this.table.async_item_methods.filter(of_list),
            };
            this.lists_specs.set(list, specs);
        }
        return specs;
    }

    /**
     * A field's signal: a plain cell without a feed, else one that reads it, writable if `write`.
     * Pending until the first snapshot, if the service hasn't published one.
     *
     * @param {unknown} init
     * @param {string | null} feed
     * @param {((value: unknown) => void) | null} write
     * @returns {Field}
     */
    signal(init, feed, write) {
        const value = this.ready ? init : PENDING;
        const cell = this.cell(value, feed, write);
        if (!this.ready) this.unsettled.push([cell, init]);
        return cell;
    }

    /**
     * @param {unknown} value
     * @param {string | null} feed
     * @param {((value: unknown) => void) | null} write
     * @returns {Field}
     */
    cell(value, feed, write) {
        if (feed === null && !write) return new Cell(value);
        let f = feed === null ? null : this.feeds.get(feed);
        if (feed !== null && !f) {
            f = new Feed(this.name, feed);
            this.feeds.set(feed, f);
        }
        return write ? new WritableCell(value, f ?? null, write) : new FeedCell(value, f ?? null);
    }

    /**
     * @param {string} method
     * @param {unknown[]} args
     */
    call(method, args) {
        return host.service_call(this.name, method, args);
    }

    /**
     * An async method: a Promise that settles when the operation does, and rejects with an
     * AbortError as soon as the owner it was called in goes.
     *
     * @param {string} method
     * @param {unknown[]} args
     * @returns {Promise<unknown>}
     */
    call_async(method, args) {
        return request(current_owner(), 'service_call_async', this.name, method, args);
    }

    /**
     * @param {string | null} list
     * @param {unknown} id
     * @param {string} field
     * @returns {(value: unknown) => void}
     */
    writer(list, id, field) {
        return (value) => host.service_write(this.name, list, id, field, value);
    }
}

/** One list field: its signal of items, and the items by id. */
class List {
    /** @type {Map<unknown, Item>} */
    items = new Map();

    /**
     * @param {Record<string, unknown>[]} values
     * @param {(values: Record<string, unknown>) => Item} make
     * @param {(init: Item[]) => Field} signal
     */
    constructor(values, make, signal) {
        this.make = make;
        for (const v of values) this.items.set(v.id, make(v));
        this.signal = signal([...this.items.values()]);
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
    const table = TABLES[name];
    if (!table) throw new Error(`svc.${name}: no schema table`);
    const { service, apply } = wrapped(name, table, host.service_state(name));
    subscribe(root, 'service_open', [name], (_, u) => apply(u));
    return service;
}

/**
 * The service object for `table` and `state`, and what applies one snapshot's update to it: lists
 * first, since an item field may name an item it adds. Until the service's first snapshot its
 * fields are pending, and that update ends it.
 *
 * @param {string} name
 * @param {Table} table
 * @param {import('../generated/host_functions.js').ServiceState} state
 * @returns {{ service: Record<string, any>,
 *   apply: (update: { lists: ListChange[], values: Record<string, unknown> }) => void }}
 */
export function wrapped(name, table, state) {
    const wrapper = new Wrapper(name, table, state.ready);
    const service = Object.freeze(build(wrapper, state.values));
    const apply = (/** @type {{ lists: ListChange[], values: Record<string, unknown> }} */ u) => {
        const first = !wrapper.ready;
        // Items the snapshot adds have their values: they aren't pending.
        wrapper.ready = true;
        for (const change of u.lists) wrapper.lists.get(change.field)?.apply(change);
        for (const [k, v] of Object.entries(u.values)) wrapper.cells.get(k)?.write(v);
        if (first) wrapper.settle();
    };
    return { service, apply };
}

/**
 * The service object: each field by its kind, then the methods.
 *
 * @param {Wrapper} wrapper
 * @param {Record<string, any>} values
 */
function build(wrapper, values) {
    const { table, cells, lists } = wrapper;
    /** @type {Record<string, any>} */
    const service = {};
    for (const { name, feed } of table.fields.filter((f) => f.kind === 'list')) {
        const make = (/** @type {Record<string, unknown>} */ v) =>
            make_item(v, name, feed, wrapper);
        const list = new List(values[name], make, (init) => wrapper.signal(init, feed, null));
        lists.set(name, list);
        service[name] = list.signal;
    }
    for (const { name, kind, list, feed, writable } of table.fields) {
        if (kind === 'constant') service[name] = values[name];
        else if (kind === 'value') {
            const write = writable ? wrapper.writer(null, null, name) : null;
            service[name] = wrapper.signal(values[name], feed, write);
            cells.set(name, service[name]);
        } else if (kind === 'item') {
            service[name] = item_field(wrapper, name, list, feed, values[name]);
        } else if (kind === 'record') {
            service[name] = record_field(wrapper, name, feed, values[name]);
        }
    }
    add_methods(service, by_name(table.methods), wrapper, false);
    add_methods(service, by_name(table.async_methods), wrapper, true);
    if (table.holds.length > 0) service.hold = holder(wrapper.name, table.holds);
    return service;
}

/**
 * `hold(intent)` (services.md, "Lifecycle"): runs the intent's feed until the current owner goes.
 *
 * @param {string} name
 * @param {string[]} holds
 */
function holder(name, holds) {
    return (/** @type {unknown} */ intent) => {
        if (typeof intent !== 'string' || !holds.includes(intent)) {
            const offered = holds.map((h) => `'${h}'`).join(', ');
            throw new TypeError(`svc.${name}.hold: one of ${offered}`);
        }
        const lease = host.service_acquire(name, intent);
        current_owner().on_cleanup(() => host.free(lease));
    };
}

/**
 * A signal of the item of `list` whose id the field holds, or null.
 *
 * @param {Wrapper} wrapper
 * @param {string} name
 * @param {string | null} list
 * @param {string | null} feed
 * @param {unknown} init
 */
function item_field(wrapper, name, list, feed, init) {
    const id = wrapper.signal(init, feed, null);
    wrapper.cells.set(name, id);
    const of = /** @type {List} */ (wrapper.lists.get(/** @type {string} */ (list)));
    return new Derive(() => {
        // Reads the list too, so an item added in the same change is found.
        of.signal.get();
        return of.items.get(id.get()) ?? null;
    });
}

/**
 * A live record (services.md, "Small records"): a frozen object of signals, one per key, all of the
 * field's feed. The service sends the whole object; each key's signal wakes only on its change.
 *
 * @param {Wrapper} wrapper
 * @param {string} name
 * @param {string | null} feed
 * @param {Record<string, unknown>} init
 */
function record_field(wrapper, name, feed, init) {
    const keys = Object.entries(init).map(
        ([k, v]) => /** @type {const} */ ([k, wrapper.signal(v, feed, null)]),
    );
    wrapper.cells.set(name, {
        write: (/** @type {Record<string, unknown>} */ value) => {
            for (const [k, cell] of keys) cell.write(value[k]);
        },
    });
    return Object.freeze(Object.fromEntries(keys));
}

/**
 * A live item from its first values: fields as signals of its list's feed, writable where the
 * table says, and methods calling the service with its id.
 *
 * @param {Record<string, unknown>} values
 * @param {string} list
 * @param {string | null} feed
 * @param {Wrapper} wrapper
 */
function make_item({ id, ...fields }, list, feed, wrapper) {
    const item = /** @type {Item & Record<string, any>} */ (new Item(id));
    const { writes, methods, async_methods } = wrapper.for_list(list);
    for (const [k, v] of Object.entries(fields)) {
        const write = writes.includes(k) ? wrapper.writer(list, id, k) : null;
        item[k] = wrapper.signal(v, feed, write);
    }
    add_methods(item, methods, wrapper, false, id);
    add_methods(item, async_methods, wrapper, true, id);
    return Object.freeze(item);
}

/**
 * Puts each method on `target` as a function of its arguments, which calls the service (with
 * `id` first, for an item's), checking the options the table says it takes last.
 *
 * @param {Record<string, any>} target
 * @param {{ name: string, method: string }[]} methods
 * @param {Wrapper} wrapper
 * @param {boolean} asynchronous whether the methods return a Promise
 * @param {unknown} [id] the item's, for an item's methods
 */
function add_methods(target, methods, wrapper, asynchronous, id) {
    const lead = id === undefined ? [] : [id];
    for (const { name, method } of methods) {
        const options = wrapper.table.method_options.find((o) => o.method === method);
        const checks = options && Object.fromEntries(options.strings.map((k) => [k, string]));
        target[name] = (/** @type {unknown[]} */ ...args) => {
            if (options && checks) check_options(options.api, checks, args.at(-1) ?? {});
            const all = [...lead, ...args];
            return asynchronous ? wrapper.call_async(method, all) : wrapper.call(method, all);
        };
    }
}

/**
 * Service methods under their own names.
 *
 * @param {string[]} names
 */
const by_name = (names) => names.map((name) => ({ name, method: name }));
