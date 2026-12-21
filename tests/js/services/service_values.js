// A service's fields as service.js makes them (services.md, "Conventions"): pending until the
// service's first snapshot, and writable fields ignoring a set to their current value. Built from a
// made-up table, so no daemon or fake is involved; the Rust side's first publish is a unit test.
import { WritableCell } from 'lunebar:/lunebar/reactive/feed.js';
import { wrapped } from 'lunebar:/lunebar/services/service.js';
import { effect } from 'lunebar';
import { assert_eq, run, settle, test } from '../harness.js';

/** @typedef {import('lunebar:/lunebar/services/service.js').FieldSpec} FieldSpec */

/**
 * @param {string} name
 * @param {FieldSpec['kind']} kind
 * @param {string | null} [list]
 * @returns {FieldSpec}
 */
const field = (name, kind, list = null) => ({ name, kind, list, feed: null, writable: false });

const TABLE = {
    fields: [
        field('version', 'constant'),
        field('level', 'value'),
        field('name', 'value'),
        field('items', 'list'),
        field('current', 'item', 'items'),
    ],
    methods: [],
    item_methods: [],
    item_writes: [],
    async_methods: [],
    async_item_methods: [],
    holds: [],
    method_options: [],
};

const NEUTRAL = { version: '1', level: null, name: null, items: [], current: null };

test('fields are pending until the first snapshot, then the rest settle', async () => {
    const { service, apply } = wrapped('test', TABLE, { values: NEUTRAL, ready: false });
    const names = ['level', 'name', 'items', 'current'];
    const pending = () => names.map((n) => service[n].pending.peek());
    assert_eq([service.version, pending()], ['1', [true, true, true, true]]);
    /** @type {unknown[]} */
    const seen = [];
    const stop = effect(() => {
        seen.push(service.level.get());
    });
    apply({
        lists: [{ field: 'items', add: [{ id: 'a', n: 1 }], update: [], remove: [], order: ['a'] }],
        values: { level: 40, current: 'a' },
    });
    await settle();
    assert_eq(pending(), [false, false, false, false]);
    assert_eq([seen, service.name.peek(), service.current.peek().n.peek()], [[40], null, 1]);
    stop();
});

test('a service that published before is never pending', () => {
    const { service } = wrapped('test', TABLE, { values: NEUTRAL, ready: true });
    assert_eq([service.level.pending.peek(), service.level.peek()], [false, null]);
});

test('a writable field ignores a set to its value unless a write is outstanding', () => {
    /** @type {unknown[]} */
    const sent = [];
    const cell = new WritableCell(50, null, (v) => sent.push(v));
    cell.set(50);
    assert_eq(sent, [], 'the value it has');
    cell.set(60);
    cell.set(50);
    assert_eq(sent, [60, 50], 'dragged back while 60 is in flight');
    cell.write(50);
    cell.set(50);
    assert_eq(sent, [60, 50], 'confirmed, so ignored again');
});

await run();
