// What public calls do with bad arguments (api.md, "Conventions"): they throw at the caller's
// line, with the call's name first.

import { current_owner, Owner } from 'lunebar:/lunebar/owner.js';
import { location } from 'lunebar:/lunebar/report.js';
import * as bar from 'lunebar';
import { assert_eq, rejection, run, test, thrown } from './harness.js';

const HERE = location(new Error()).file;

/**
 * Each call with an unknown option, and the message it should throw.
 *
 * @type {[string, () => unknown, string][]}
 */
const UNKNOWN = [
    ['bar.poll', () => bar.poll(1, () => 0, /** @type {any} */ ({ intit: 0 })), 'init'],
    ['bar.poll', () => bar.poll(1, ['true'], /** @type {any} */ ({ prase: 'json' })), 'parse'],
    ['bar.exec', () => bar.exec(['true'], /** @type {any} */ ({ timout: 1 })), 'timeout'],
    ['bar.socket', () => bar.socket('/x', /** @type {any} */ ({ on_mesage() {} })), 'on_message'],
    ['bar.process', () => bar.process(['true'], /** @type {any} */ ({ restrat: true })), 'restart'],
    [
        'bar.http.request',
        () => bar.http.request('http://x', /** @type {any} */ ({ heders: {} })),
        'headers',
    ],
    ['bar.http.get', () => bar.http.get('http://x', /** @type {any} */ ({ qurey: {} })), 'query'],
    [
        'bar.http.delete',
        () => bar.http.delete('http://x', /** @type {any} */ ({ chek: false })),
        'check',
    ],
    ['bar.ws', () => bar.ws('ws://x', /** @type {any} */ ({ on_opne() {} })), 'on_open'],
    ['bar.watch.file', () => bar.watch.file('x', /** @type {any} */ ({ formt: 'json' })), 'format'],
    ['bar.follow', () => bar.follow(['true'], /** @type {any} */ ({ lingr: 1 })), 'linger'],
    ['bar.source', () => bar.source(() => {}, /** @type {any} */ ({ int: 0 })), 'init'],
    [
        'bar.family',
        () => bar.family(() => bar.state(0), /** @type {any} */ ({ lnger: 1 })),
        'linger',
    ],
    [
        'bar.levels',
        () => bar.levels(bar.state(0), {}, /** @type {any} */ ({ bellow: true })),
        'below',
    ],
    [
        'bar.dbus.session.proxy',
        () => bar.dbus.session.proxy('org.x', /** @type {any} */ ({ ifce: 'org.x' })),
        'iface',
    ],
    [
        'bar.dbus.system.objects',
        () => bar.dbus.system.objects('org.x', '/', /** @type {any} */ ({ pik: '.' })),
        'pick',
    ],
    [
        'ws.request',
        () => bar.ws('ws://x').request({}, /** @type {any} */ ({ timout: 1 })),
        'timeout',
    ],
    [
        'bar.dropdown.open',
        () => bar.dropdown.open('x', /** @type {any} */ ({ ouput: 'a' })),
        'output',
    ],
    [
        'bar.dropdown.close',
        () => bar.dropdown.close('x', /** @type {any} */ ({ ouput: 'a' })),
        'output',
    ],
    [
        'bar.dropdown.toggle',
        () => bar.dropdown.toggle('x', /** @type {any} */ ({ ouput: 'a' })),
        'output',
    ],
    [
        'bar.icon.battery',
        () => bar.icon.battery(50, /** @type {any} */ ({ chargng: true })),
        'charging',
    ],
    ['bar.icon.wifi', () => bar.icon.wifi(50, /** @type {any} */ ({ lokc: true })), 'lock'],
    [
        'bar.dropdowns.mixer',
        () => bar.dropdowns.mixer(/** @type {any} */ ({ input: false })),
        'inputs',
    ],
    [
        'bar.format.duration',
        () => bar.format.duration(5, /** @type {any} */ ({ styl: 'clock' })),
        'style',
    ],
];

test('an unknown option throws at the caller, with a suggestion', () => {
    for (const [api, call, meant] of UNKNOWN) {
        const e = thrown(call);
        const key = /'(\w+)' is not an option/.exec(e.message)?.[1];
        assert_eq(e.message, `${api}: '${key}' is not an option (did you mean '${meant}'?)`);
        assert_eq(location(e).file, HERE);
    }
});

test('an option of the wrong type throws, naming the option', () => {
    assert_eq(
        thrown(() => bar.exec(['true'], /** @type {any} */ ({ timeout: true }))).message,
        "bar.exec: 'timeout': expected seconds, or a string like '200ms', got true",
    );
    assert_eq(
        thrown(() => bar.ws('ws://x', /** @type {any} */ ({ protocols: 'a' }))).message,
        'bar.ws: \'protocols\': expected a list of strings, got the string "a"',
    );
});

/**
 * Calls with a bad function, signal or command, and what they throw.
 *
 * @type {[() => unknown, string][]}
 */
const BAD = [
    [() => bar.effect(/** @type {any} */ (5)), 'bar.effect: expected a function, got 5'],
    [
        () => bar.derive(/** @type {any} */ (async () => 1)),
        'bar.derive: expected a function that returns the value (for work that waits, use bar.poll or bar.effect), got a function',
    ],
    [
        () => bar.state(1).map(/** @type {any} */ (5)),
        'signal.map: expected a function that returns the value (for work that waits, use bar.poll or bar.effect), got 5',
    ],
    [
        () => bar.levels(/** @type {any} */ (5), {}),
        'bar.levels: the value: expected a signal, got 5',
    ],
    [
        () => bar.levels(bar.state(0), /** @type {any} */ ({ warning: '70' })),
        'bar.levels: the thresholds: expected an object of numbers by level, { warning: 70 }, got an object',
    ],
    [
        () => bar.exec(/** @type {any} */ ('ls')),
        `bar.exec: expected a command like ['foot'], got the string "ls"`,
    ],
    [
        () => bar.follow(/** @type {any} */ (['a', 1])),
        "bar.follow: expected a command of strings (item 1 isn't), got an array",
    ],
    [() => bar.every(0, () => {}), 'bar.every: the interval: expected an interval above 0, got 0'],
    [
        () => bar.icon.app(/** @type {any} */ (5)),
        "bar.icon.app: expected an app id, such as 'firefox', got 5",
    ],
    [
        () => bar.icon.glyph(0),
        'bar.icon.glyph: the codepoint: expected a codepoint, such as 0xf0e0, got 0',
    ],
    [
        () => bar.apps.lookup(/** @type {any} */ (null)),
        'bar.apps.lookup: the app id: expected a string, got null',
    ],
    [() => bar.fields(/** @type {any} */ ({})), 'bar.fields: expected a signal, got an object'],
    [() => bar.try_import(/** @type {any} */ (5)), 'bar.try_import: expected a string, got 5'],
    [
        () => bar.after(1, /** @type {any} */ (null)),
        'bar.after: what to run: expected a function, got null',
    ],
    [() => bar.history(bar.state(0), 0), 'bar.history: n: expected a whole number above 0, got 0'],
    [
        () => bar.on_cleanup(/** @type {any} */ ('x')),
        'bar.on_cleanup: expected a function, got the string "x"',
    ],
    [
        () => bar.ws('http://x'),
        'bar.ws: the URL: expected a ws:// or wss:// URL, got the string "http://x"',
    ],
];

test('a bad function, signal or command throws at the caller', () => {
    for (const [call, message] of BAD) {
        const e = thrown(call);
        assert_eq(e.message, message);
        assert_eq(location(e).file, HERE);
    }
});

test('a derive that returns a Promise keeps its last value, none at first', () => {
    const d = bar.derive(() => /** @type {any} */ (Promise.resolve(1)));
    assert_eq(d.get(), undefined);
    assert_eq(d.pending.get(), true);
});

test('failures are instances of the exported error classes', async () => {
    const exec_error = await rejection(bar.exec(['false']));
    assert_eq(exec_error instanceof bar.ExecError, true);
    const owner = new Owner(current_owner());
    const pending = owner.run(() => bar.sleep(10));
    owner.dispose();
    assert_eq((await rejection(pending)) instanceof bar.AbortError, true);
    const pick_error = await rejection(bar.exec(['echo', '{}'], { pick: '.[' }));
    assert_eq(pick_error instanceof bar.PickError, true);
});

test('options left undefined count as not given', () => {
    bar.levels(bar.state(0), { low: 1 }, { below: undefined });
});

await run();
