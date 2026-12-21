// `bar.icon`, the config's `icons` settings and `bar.apps` (icons.md, #92), without a display:
// references, level helpers, resolution and app lookup. `w.icon` itself is in icon_widgets.js.

import { host } from 'lunebar:/lunebar/core/host.js';
import { CODEPOINTS } from 'lunebar:/lunebar/icons/codepoints.js';
import { IconRef, resolve } from 'lunebar:/lunebar/icons/icon.js';
import { configure_icons } from 'lunebar:/lunebar/icons/settings.js';
import { ConfigError } from 'lunebar:/lunebar/runtime/config.js';
import { apps, icon } from 'lunebar';
import { assert_eq, run, test, thrown } from '../harness.js';

/**
 * `fn` run with `icons` as the config's settings, put back to the defaults after.
 *
 * @template T
 * @param {unknown} icons
 * @param {() => T} fn
 */
function with_icons(icons, fn) {
    configure_icons(icons);
    try {
        return fn();
    } finally {
        configure_icons({});
    }
}

/** @param {unknown} ref */
const name_of = (ref) => (ref instanceof IconRef ? ref.value : null);

test('every embedded name is a reference, one per name, and bar.icon is frozen', () => {
    assert_eq(icon.cpu instanceof IconRef, true);
    const [first, second] = [icon.cpu, icon.cpu];
    assert_eq(first === second, true);
    assert_eq(Object.keys(CODEPOINTS).length > 80, true);
    assert_eq(Object.isFrozen(icon), true);
    assert_eq(thrown(() => Object.assign(icon, { cpu: 1 })).name, 'TypeError');
});

test('a named icon resolves to the embedded SVG by default', () => {
    assert_eq(resolve(icon.github), { kind: 'theme', value: 'lunebar-github-symbolic' });
    assert_eq(resolve('printer-symbolic'), { kind: 'theme', value: 'printer-symbolic' });
    assert_eq(resolve('/home/me/icon.svg'), { kind: 'file', value: '/home/me/icon.svg' });
    assert_eq(resolve(null), { kind: 'none', value: null });
});

test('an unknown name throws when resolved, with a suggestion', () => {
    assert_eq(
        thrown(() => resolve(icon.cpuu)).message,
        "bar.icon.cpuu: unknown icon (did you mean 'cpu'?)",
    );
});

test('a name from Object.prototype is an unknown icon', () => {
    for (const name of ['constructor', 'toString', '__proto__']) {
        assert_eq(
            thrown(() => resolve(new IconRef('named', name))).message.includes('unknown icon'),
            true,
            name,
        );
    }
});

test('icons.names overrides a name, or adds one', () => {
    const names = { cpu: 'my-cpu-symbolic', printer: '/icons/printer.svg' };
    with_icons({ names }, () => {
        assert_eq(resolve(icon.cpu), { kind: 'theme', value: 'my-cpu-symbolic' });
        assert_eq(resolve(icon.printer), { kind: 'file', value: '/icons/printer.svg' });
    });
});

// The last private-use codepoint, which no font has.
const UNCOVERED = 0x10fffd;

test('a glyph no font has falls back', () => {
    assert_eq(host.glyph_covered(UNCOVERED), false);
    with_icons({ style: 'glyph', names: { github: { glyph: UNCOVERED } } }, () => {
        assert_eq(resolve(icon.github), { kind: 'theme', value: 'lunebar-github-symbolic' });
    });
    const mail = icon.glyph(UNCOVERED, 'mail-symbolic');
    assert_eq(resolve(mail), { kind: 'theme', value: 'mail-symbolic' });
    assert_eq(resolve(icon.glyph(UNCOVERED, icon.bell)), {
        kind: 'theme',
        value: 'lunebar-bell-symbolic',
    });
    assert_eq(resolve(icon.glyph(UNCOVERED)), { kind: 'none', value: null });
    with_icons({ names: { rocket: { glyph: UNCOVERED } } }, () => {
        assert_eq(resolve(icon.rocket), { kind: 'none', value: null });
    });
});

test('a codepoint must be a Unicode scalar value', () => {
    for (const bad of [0, -1, 0xd800, 0xdfff, 0x110000, 1.5]) {
        const glyph = thrown(() => icon.glyph(bad)).message;
        assert_eq(glyph.startsWith('bar.icon.glyph: the codepoint: expected'), true, `${bad}`);
        const { message } = thrown(() => configure_icons({ names: { cpu: { glyph: bad } } }));
        assert_eq(message.startsWith('icons.names.cpu'), true, `${bad}`);
    }
    configure_icons({});
});

test('an app icon goes to the host, unless icons.apps names it', () => {
    assert_eq(resolve(icon.app('firefox')), { kind: 'app', value: 'firefox' });
    with_icons({ apps: { 'Org.Wezfurlong.Wezterm': 'utilities-terminal' } }, () => {
        assert_eq(resolve(icon.app('org.wezfurlong.wezterm')), {
            kind: 'theme',
            value: 'utilities-terminal',
        });
    });
    with_icons({ apps: (/** @type {string} */ id) => (id === 'kitty' ? 'cat' : null) }, () => {
        assert_eq(resolve(icon.app('kitty')), { kind: 'theme', value: 'cat' });
        assert_eq(resolve(icon.app('foot')), { kind: 'app', value: 'foot' });
    });
});

test('level helpers pick the step', () => {
    assert_eq(name_of(icon.battery(54)), 'battery_50');
    assert_eq(name_of(icon.battery(100, { charging: true })), 'battery_charging_100');
    assert_eq(name_of(icon.battery(2)), 'battery_alert');
    assert_eq(name_of(icon.battery(2, { charging: true })), 'battery_charging_10');
    assert_eq(name_of(icon.battery(null)), 'battery_unknown');
    assert_eq(name_of(icon.volume(0)), 'volume_muted');
    assert_eq(name_of(icon.volume(80, true)), 'volume_muted');
    assert_eq(name_of(icon.volume(20)), 'volume_low');
    assert_eq(name_of(icon.volume(150)), 'volume_high');
    assert_eq(name_of(icon.wifi(null)), 'wifi_off');
    assert_eq(name_of(icon.wifi(0)), 'wifi_strength_0');
    assert_eq(name_of(icon.wifi(100)), 'wifi_strength_4');
    assert_eq(name_of(icon.wifi(100, { lock: true })), 'wifi_strength_4_lock');
    assert_eq(name_of(icon.wifi(null, { lock: true })), 'wifi_off', 'no signal, no lock');
    assert_eq(name_of(icon.brightness(50)), 'brightness_medium');
    assert_eq(name_of(icon.brightness(null)), 'brightness_medium');
    assert_eq(name_of(icon.volume(null)), 'volume_muted');
    // Every name a helper hands out is embedded.
    for (const n of [0, 5, 15, 33, 50, 67, 99, 100]) {
        for (const ref of [icon.battery(n), icon.battery(n, { charging: true }), icon.volume(n)]) {
            assert_eq(String(name_of(ref)) in CODEPOINTS, true, `${name_of(ref)}`);
        }
        for (const ref of [icon.wifi(n), icon.brightness(n)]) {
            assert_eq(String(name_of(ref)) in CODEPOINTS, true, `${name_of(ref)}`);
        }
    }
});

test('bad icons settings are config errors', () => {
    for (const bad of [
        { style: 'font' },
        { names: { cpu: 3 } },
        { apps: [] },
        { colour: 1 },
        'svg',
    ]) {
        const { message } = thrown(() => configure_icons(bad));
        assert_eq(message.startsWith('icons'), true, JSON.stringify(bad));
    }
    try {
        configure_icons({ style: 'font' });
    } catch (e) {
        assert_eq(e instanceof ConfigError, true);
    }
    configure_icons({});
});

test('bar.apps.lookup finds an app the way app icons do', async () => {
    host.fake_apps([
        {
            id: 'org.mozilla.firefox',
            name: 'Firefox',
            icon: 'firefox',
            actions: [{ id: 'new-private-window', name: 'New Private Window' }],
        },
        { id: 'code', name: 'Code', wm_class: 'Code-OSS' },
    ]);
    const firefox = await apps.lookup('firefox');
    assert_eq(firefox?.name, 'Firefox');
    assert_eq(firefox?.actions, [{ id: 'new-private-window', name: 'New Private Window' }]);
    assert_eq(typeof firefox?.launch_action, 'function');
    assert_eq((await apps.lookup('code-oss'))?.id, 'code');
    assert_eq(await apps.lookup('nope'), null);
});

await run();
