// The helpers that cut custom widget code (api.md, "Reactivity"; #179): `s.choose`, `s.toggle`,
// `bar.fields`, `bar.levels` and `bar.format`.

import { host } from 'lunebar:/lunebar/core/host.js';
import {
    changing,
    is_writable,
    peek_of,
    setter,
    value_of,
} from 'lunebar:/lunebar/reactive/signal.js';

/** @template T @typedef {import('lunebar:/lunebar/reactive/signal.js').State<T>} State */
import { scroll_sign } from 'lunebar:/lunebar/widgets/runtime/common.js';
import { derive, effect, fields, format, history, levels, state } from 'lunebar';
import { assert_eq, run, settle, test, thrown } from '../harness.js';

/** @param {Record<string, () => boolean>} classes */
const lit = (classes) =>
    Object.entries(classes)
        .filter(([, on]) => on())
        .map(([name]) => name);

test('choose follows a boolean signal', async () => {
    const dnd = state(false);
    const icon = dnd.choose('off', 'on');
    /** @type {unknown[]} */
    const seen = [];
    effect(() => seen.push(icon.get()));
    dnd.set(true);
    await settle();
    assert_eq(seen, ['on', 'off']);
});

test('toggle flips a writable boolean', () => {
    const s = state(false);
    s.toggle();
    assert_eq(s.peek(), true);
    s.toggle();
    assert_eq(s.peek(), false);
});

test('fields splits a signal of an object into field signals', async () => {
    const s = state({ count: 1, dnd: false });
    const { count, dnd } = fields(s);
    /** @type {unknown[]} */
    const seen = [];
    effect(() => seen.push([count.get(), dnd.get()]));
    s.set({ count: 2, dnd: true });
    await settle();
    assert_eq(seen, [
        [1, false],
        [2, true],
    ]);
});

test('fields, levels and history take a function or a plain value', async () => {
    const n = state(80);
    assert_eq(fields(() => ({ a: n.get() })).a.get(), 80);
    assert_eq(fields({ a: 1 }).a.get(), 1);
    assert_eq(lit(levels(() => n.get() / 2, { warning: 30 })), ['warning']);
    assert_eq(lit(levels(95, { warning: 70, critical: 90 })), ['critical']);
    const last = history(() => n.get() + 1, 2);
    /** @type {unknown[]} */
    const seen = [];
    effect(() => seen.push(last.get()));
    n.set(90);
    await settle();
    assert_eq(seen.at(-1), [81, 91]);
});

test('a field holding a writable signal sets the current item', () => {
    const a = { on: state(false) };
    const b = { on: state(false) };
    const item = state(/** @type {{ on: State<boolean> } | null} */ (a));
    const { on } = fields(item);
    on.set(true);
    assert_eq([a.on.peek(), b.on.peek()], [true, false]);
    item.set(b);
    on.set(true);
    assert_eq(b.on.peek(), true, 'the item at the time of the set');
    item.set(null);
    on.set(false);
    assert_eq(b.on.peek(), true, 'a no-op while there is no item');
});

test("a fields() field is writable only when the item's field is", () => {
    const plain = fields(state({ n: 1, on: state(false) }));
    assert_eq(is_writable(plain.n), false, 'a plain value');
    assert_eq(plain.n.set, undefined);
    assert_eq(is_writable(plain.on), true, 'a writable signal');
    plain.on.toggle();
    assert_eq(plain.on.peek(), true);
    plain.on.update((/** @type {boolean} */ v) => !v);
    assert_eq(plain.on.peek(), false);
    const item = state(/** @type {Record<string, unknown>} */ ({ on: state(false) }));
    const swapped = fields(item).on;
    item.set({ on: derive(() => false) });
    assert_eq(thrown(() => swapped.set(true)).message, "bar.fields: 'on' isn't a writable signal");
});

test('a fields() field of a null item is writable, and writes once an item arrives', () => {
    const item = state(/** @type {Record<string, unknown> | null} */ (null));
    const on = fields(item).on;
    assert_eq(is_writable(on), true);
    on.set(true);
    const target = state(false);
    item.set({ on: target });
    on.set(true);
    assert_eq(target.peek(), true);
    item.set({ on: 1 });
    assert_eq(thrown(() => on.set(false)).message, "bar.fields: 'on' isn't a writable signal");
});

test('levels are exclusive; the most severe reached wins', () => {
    const cpu = state(50);
    const classes = levels(cpu, { warning: 70, critical: 90 });
    const seen = [50, 70, 89, 90, 100].map((v) => {
        cpu.set(v);
        return lit(classes);
    });
    assert_eq(seen, [[], ['warning'], ['warning'], ['critical'], ['critical']]);
});

test('a value that does not apply reaches no level, above or below', () => {
    const v = state(/** @type {number | null} */ (null));
    const above = levels(v, { warning: 70, critical: 90 });
    const below = levels(v, { warning: 20, critical: 10 }, { below: true });
    assert_eq([lit(above), lit(below)], [[], []]);
});

test('levels below: a low value is the severe one', () => {
    const battery = state(50);
    const classes = levels(battery, { warning: 20, critical: 10 }, { below: true });
    const seen = [50, 20, 11, 10, 0].map((v) => {
        battery.set(v);
        return lit(classes);
    });
    assert_eq(seen, [[], ['warning'], ['warning'], ['critical'], ['critical']]);
});

test('a choose nothing reads is freed', async () => {
    const s = state(true);
    /** @type {WeakRef<object>[]} */
    const refs = [];
    (() => {
        const c = s.choose(1, 2);
        effect(() => c.get())();
        refs.push(new WeakRef(c));
    })();
    await settle();
    host.gc();
    assert_eq(
        refs.map((r) => r.deref() === undefined),
        [true],
    );
});

test('format: percent, duration, bytes, celsius; null is empty', () => {
    assert_eq([format.percent(39.6), format.percent(null), format.percent(0)], ['40%', '', '0%']);
    assert_eq(
        [format.duration(7800), format.duration(2400), format.duration(3600), format.duration(5)],
        ['2 h 10 min', '40 min', '1 h', '1 min'],
    );
    assert_eq(
        [format.bytes(512), format.bytes(1536), format.bytes(12 * 2 ** 30), format.bytes(null)],
        ['512 B', '1.5 KiB', '12 GiB', ''],
    );
    assert_eq([format.celsius(45.4), format.celsius(null)], ['45°C', '']);
});

test('format.ago: just now under a minute, then minutes, hours and days', () => {
    const now = 1_000_000_000_000;
    const ago = (/** @type {number} */ s) => format.ago(now - s * 1000, now);
    assert_eq(
        [ago(30), ago(300), ago(3 * 3600 + 59 * 60), ago(2 * 86400), format.ago(null, now)],
        ['just now', '5 min ago', '3 h ago', '2 d ago', ''],
    );
});

test("format.duration's clock style", () => {
    const clock = (/** @type {number} */ s) => format.duration(s, { style: 'clock' });
    assert_eq([clock(225), clock(3723), clock(5), clock(0)], ['3:45', '1:02:03', '0:05', '0:00']);
});

test('format.time: ms in a time zone, or a date as that local day', () => {
    assert_eq(format.time(90_000, '%Y-%m-%d %H:%M', { timezone: 'UTC' }), '1970-01-01 00:01');
    assert_eq(format.time(0, '%H:%M', { timezone: 'Asia/Kolkata' }), '05:30');
    assert_eq(format.time('2026-12-09', '%Y-%m-%d %H:%M'), '2026-12-09 00:00');
    assert_eq(format.time(null, '%H'), '');
});

test('format: bad arguments and unknown options throw at the call', () => {
    const message = (/** @type {() => unknown} */ fn) => thrown(fn).message;
    assert_eq(
        [
            message(() => format.time('2026-02-30', '%d')),
            message(() => format.time(0, '%d', /** @type {any} */ ({ timzone: 'UTC' }))),
            message(() => format.time(0, '%d', { timezone: 'Mars/Base' })),
            message(() => format.percent(/** @type {any} */ ('40'))),
            message(() => format.duration(5, /** @type {any} */ ({ style: 'digital' }))),
        ],
        [
            `bar.format.time: when: expected ms since the epoch, or a date like '2026-12-09', got the string "2026-02-30"`,
            "bar.format.time: 'timzone' is not an option (did you mean 'timezone'?)",
            `bar.format.time: 'timezone': expected an IANA time zone, such as 'Europe/Berlin', got the string "Mars/Base"`,
            'bar.format.percent: expected a number, got the string "40"',
            `bar.format.duration: 'style': expected one of 'words', 'clock', got the string "digital"`,
        ],
    );
});

test('setter: the handler given, else a writable signal’s set, else a throw', () => {
    const s = state(1);
    setter(s, undefined, 'w.cycle', 'on_change')(2);
    assert_eq(s.peek(), 2);
    /** @type {unknown[]} */
    const asked = [];
    setter(s, (v) => asked.push(v), 'w.cycle', 'on_change')(3);
    assert_eq([s.peek(), asked], [2, [3]]);
    const { message } = thrown(() =>
        setter(
            derive(() => 1),
            undefined,
            'w.cycle',
            'on_change',
        ),
    );
    assert_eq(message, 'w.cycle: give on_change, or a writable signal to set');
});

test('value_of and peek_of read through a signal, and pass anything else', () => {
    const s = state(3);
    assert_eq([value_of(s), peek_of(s), value_of(4), peek_of(null)], [3, 3, 4, null]);
});

test('changing skips null and the value the signal has', () => {
    const s = state('a');
    /** @type {unknown[]} */
    const asked = [];
    const choose = changing(s, (v) => asked.push(v));
    choose('a');
    choose(null);
    choose('b');
    assert_eq(asked, ['b']);
});

test('a scroll step up or right is +1; down is +1 along a list', () => {
    const dirs = ['up', 'down', 'left', 'right'];
    assert_eq(
        dirs.map((d) => scroll_sign(d)),
        [1, -1, -1, 1],
    );
    assert_eq(
        dirs.map((d) => scroll_sign(d, true)),
        [-1, 1, -1, 1],
    );
});

await run();
