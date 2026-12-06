// svc.battery and svc.power (services.md) over fake daemons: fields and live devices, the feeds
// leased while read, the profile written and confirmed, and the widgets' pure helpers (durations,
// tooltips, profile cycling and stepping).
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, run, settle, test } from './harness.js';

const LAPTOP = {
    id: '/display',
    kind: 'battery',
    percent: 54,
    state: 'discharging',
    time_to_empty: 7800,
    rate: 9.5,
};
const DEVICES = [
    { id: '/mouse', kind: 'mouse', name: 'MX Master', percent: 80, state: 'discharging' },
    { id: '/bat0', kind: 'battery', name: 'Laptop', percent: 54, state: 'discharging' },
    { id: '/ac', kind: 'line_power', name: 'AC' },
];
const PROFILES = ['power-saver', 'balanced', 'performance'];

host.fake_battery({ on_battery: true, display: LAPTOP, devices: DEVICES });
host.fake_power({ logind: true, profile: 'balanced', profiles: PROFILES });
const { effect, svc } = await import('lunebar');
const { current_owner, Owner } = await import('lunebar:/lunebar/owner.js');
const { format_duration, summary } = await import('lunebar:/lunebar/builtins/battery.js');
const { device_tooltip } = await import('lunebar:/lunebar/builtins/peripherals.js');
const { next, stepped } = await import('lunebar:/lunebar/builtins/power_profile.js');
host.service_configure('battery', { linger: 0 });
host.service_configure('power', { linger: 0 });

/** @param {() => unknown} fn */
function reading(fn) {
    const owner = new Owner(current_owner());
    owner.run(() => effect(fn));
    return () => owner.dispose();
}

// First: a peek touches the feed for a few seconds.
test('the battery feed runs while read', async () => {
    assert_eq(host.battery_following(), false);
    /** @type {unknown} */
    let state = null;
    const stop = reading(() => {
        state = svc.battery.state.get();
    });
    assert_eq([host.battery_following(), state], [true, 'discharging']);
    host.fake_battery({
        on_battery: false,
        display: { ...LAPTOP, state: 'charging' },
        devices: [],
    });
    await settle();
    assert_eq(state, 'charging');
    stop();
    await settle();
    assert_eq(host.battery_following(), false);
});

test('the battery is the display device; devices leave out the AC adapter', () => {
    host.fake_battery({ on_battery: true, display: LAPTOP, devices: DEVICES });
    const b = svc.battery;
    assert_eq(
        [b.available.peek(), b.percent.peek(), b.state.peek(), b.on_battery.peek()],
        [true, 54, 'discharging', true],
    );
    assert_eq([b.time_to_empty.peek(), b.rate.peek()], [7800, 9.5]);
    assert_eq(Number.isNaN(b.time_to_full.peek()), true);
    const ids = b.devices.peek().map((/** @type {{ id: string }} */ d) => d.id);
    assert_eq(ids, ['/bat0', '/mouse']);
});

test('no laptop battery: unavailable and neutral', () => {
    host.fake_battery({ on_battery: true, display: null, devices: DEVICES });
    const b = svc.battery;
    assert_eq([b.available.peek(), b.state.peek(), b.on_battery.peek()], [false, null, false]);
    assert_eq(b.devices.peek().length, 2, 'devices are listed while UPower runs');
});

test('the profile is written and moves when the daemon confirms', async () => {
    const p = svc.power;
    assert_eq([p.available.peek(), p.profile.peek(), p.degraded.peek()], [true, 'balanced', null]);
    assert_eq(p.profiles.peek(), PROFILES);
    host.power_requests();
    p.profile.set('performance');
    assert_eq(host.power_requests(), ['performance']);
    await settle();
    assert_eq(p.profile.peek(), 'performance');
    let message = '';
    try {
        p.profile.set('turbo');
    } catch (e) {
        message = e instanceof Error ? e.message : String(e);
    }
    assert_eq(message.includes('one of [power-saver, balanced, performance]'), true, message);
});

test('durations and the tooltip summary', () => {
    assert_eq(
        [format_duration(7800), format_duration(2400), format_duration(3600)],
        ['2 h 10 min', '40 min', '1 h'],
    );
    const charge = {
        percent: 54,
        state: 'discharging',
        on_battery: true,
        time_to_empty: 7800,
        time_to_full: Number.NaN,
        rate: Number.NaN,
    };
    assert_eq(summary(charge), 'Battery 54% · 2 h 10 min left');
    assert_eq(summary({ ...charge, rate: 9 }), 'Battery 54% · 2 h 10 min left · 9.0 W');
    assert_eq(
        summary({ ...charge, state: 'charging', time_to_full: 2400 }),
        'Battery 54% · full in 40 min',
    );
    assert_eq(summary({ ...charge, state: 'full' }), 'Battery full');
    assert_eq(
        summary({ ...charge, state: 'unknown', on_battery: false }),
        'Battery 54% · plugged in',
    );
    assert_eq(summary({ ...charge, time_to_empty: Number.NaN }), 'Battery 54% · on battery');
});

test("a peripheral's tooltip escapes its model for markup", () => {
    const headset = {
        id: '/hs',
        kind: 'headset',
        name: 'B&O <H9>',
        percent: 40,
        state: 'charging',
    };
    host.fake_battery({ on_battery: false, display: null, devices: [headset] });
    assert_eq(device_tooltip(svc.battery.devices.peek()[0]), 'B&#38;O &#60;H9&#62; 40% · charging');
});

test('a click cycles round; scrolling stops at the ends', () => {
    assert_eq(
        [next(PROFILES, 'balanced'), next(PROFILES, 'performance')],
        ['performance', 'power-saver'],
    );
    assert_eq(next([], null), null);
    assert_eq(
        [stepped(PROFILES, 'performance', 'up'), stepped(PROFILES, 'balanced', 'down')],
        ['performance', 'power-saver'],
    );
    assert_eq(
        [stepped(PROFILES, 'power-saver', 'down'), stepped(PROFILES, null, 'up')],
        ['power-saver', null],
    );
});

await run();
