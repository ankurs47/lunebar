// What public calls do with bad arguments (api.md, "Conventions"): they throw at the caller's
// line, with the call's name first.

import { location } from 'lunebar:/lunebar/report.js';
import * as bar from 'lunebar';
import { assert_eq, run, test, thrown } from './harness.js';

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

test('options left undefined count as not given', () => {
    bar.levels(bar.state(0), { low: 1 }, { below: undefined });
});

await run();
