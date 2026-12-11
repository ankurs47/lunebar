// `console`'s formatting: `%` directives, and values shown by kind rather than as `{}` (#167).

import { format, inspect } from 'lunebar:/lunebar/console.js';
import { assert_eq, run, test } from './harness.js';

test('format: directives take arguments in order; the rest follow, inspected', () => {
    assert_eq(
        [
            format(['%s has %d items (%f%%)', 'cart', 3.7, 0.5]),
            format(['%s and %s', 'one']),
            format(['n=%i', 2, { a: 1 }]),
            format([1, 'two']),
            format([]),
        ],
        ['cart has 3 items (0.5%)', 'one and %s', 'n=2 { a: 1 }', '1 two', ''],
    );
});

test('inspect: strings and errors at the top level as they are', () => {
    assert_eq([inspect('plain'), inspect(['nested'])], ['plain', '["nested"]']);
    const text = inspect(new Error('boom'));
    assert_eq(text.startsWith('Error: boom'), true, text);
});

test('inspect: Date and RegExp as their text', () => {
    assert_eq(
        [inspect(new Date(0)), inspect(new Date(Number.NaN)), inspect(/a+b/gi)],
        ['1970-01-01T00:00:00.000Z', 'Invalid Date', '/a+b/gi'],
    );
});

test('inspect: Map and Set with their size and contents', () => {
    /** @type {Map<unknown, unknown>} */
    const map = new Map();
    map.set('wifi', { up: true }).set(1, 0);
    assert_eq(
        [
            inspect(map),
            inspect(new Set([1, 'a'])),
            inspect(new Map()),
        ],
        ['Map(2) { "wifi" => { up: true }, 1 => 0 }', 'Set(2) { 1, "a" }', 'Map(0) {}'],
    );
});

test('inspect: typed arrays, buffers and views', () => {
    assert_eq(
        [
            inspect(new Uint8Array([1, 2])),
            inspect(new BigInt64Array([3n])),
            inspect(new ArrayBuffer(4)),
            inspect(new DataView(new ArrayBuffer(2))),
        ],
        ['Uint8Array(2) [1, 2]', 'BigInt64Array(1) [3n]', 'ArrayBuffer(4)', 'DataView(2)'],
    );
});

test('inspect: class instances are named; cycles and deep nesting are cut', () => {
    class Point {
        x = 1;
    }
    /** @type {Record<string, unknown>} */
    const cycle = { a: 1 };
    cycle.self = cycle;
    assert_eq(
        [
            inspect(new Point()),
            inspect(Object.create(null)),
            inspect(cycle),
            inspect([[[[[[1]]]]]]),
        ],
        ['Point { x: 1 }', '{}', '{ a: 1, self: [circular] }', '[[[[[[...]]]]]]'],
    );
});

await run();
