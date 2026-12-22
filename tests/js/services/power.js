// svc.battery and svc.power (services.md) over fake daemons: fields and live devices, the feeds
// leased while read, the profile written and confirmed, and the widgets' pure helpers (durations,
// tooltips, profile cycling and stepping).
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, reading, run, settle, test, thrown } from '../harness.js';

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

host.fake_service('battery', { on_battery: true, display: LAPTOP, devices: DEVICES });
host.fake_service('power', { logind: true, profile: 'balanced', profiles: PROFILES });
const { svc } = await import('lunebar');
const { summary } = await import('lunebar:/builtins/battery.js');
const { device_tooltip } = await import('lunebar:/builtins/peripherals.js');
const { next, stepped } = await import('lunebar:/lunebar/widgets/controls/cycle.js');
host.service_configure('battery', { linger: 0 });
host.service_configure('power', { linger: 0 });

// First: a peek touches the feed for a few seconds.
test('the battery feed runs while read', async () => {
    assert_eq(host.service_following('battery'), false);
    /** @type {unknown} */
    let state = null;
    const stop = reading(() => {
        state = svc.battery.state.get();
    });
    await settle();
    assert_eq([host.service_following('battery'), state], [true, 'discharging']);
    host.fake_service('battery', {
        on_battery: false,
        display: { ...LAPTOP, state: 'charging' },
        devices: [],
    });
    await settle();
    assert_eq(state, 'charging');
    stop();
    await settle();
    assert_eq(host.service_following('battery'), false);
});

test('the battery is the display device; devices leave out the AC adapter', () => {
    host.fake_service('battery', { on_battery: true, display: LAPTOP, devices: DEVICES });
    const b = svc.battery;
    assert_eq(
        [b.available.peek(), b.percent.peek(), b.state.peek(), b.on_battery.peek()],
        [true, 54, 'discharging', true],
    );
    assert_eq([b.time_to_empty.peek(), b.rate.peek()], [7800, 9.5]);
    assert_eq(b.time_to_full.peek(), null);
    const ids = b.devices.peek().map((/** @type {{ id: string }} */ d) => d.id);
    assert_eq(ids, ['/bat0', '/mouse']);
});

test('no laptop battery: unavailable and neutral', () => {
    host.fake_service('battery', { on_battery: true, display: null, devices: DEVICES });
    const b = svc.battery;
    assert_eq([b.available.peek(), b.state.peek(), b.on_battery.peek()], [false, null, false]);
    assert_eq(b.devices.peek().length, 2, 'devices are listed while UPower runs');
});

test('the profile is written and moves when the daemon confirms', async () => {
    const p = svc.power;
    assert_eq([p.available.peek(), p.profile.peek(), p.degraded.peek()], [true, 'balanced', null]);
    assert_eq(p.profiles.peek(), PROFILES);
    host.service_requests('power');
    p.profile.set('performance');
    assert_eq(host.service_requests('power'), ['performance']);
    await settle();
    assert_eq(p.profile.peek(), 'performance');
    const { message } = thrown(() => p.profile.set('turbo'));
    assert_eq(message.includes('one of [power-saver, balanced, performance]'), true, message);
});

test('stay_awake is written outside the feed and held until written false', async () => {
    const p = svc.power;
    host.service_requests('power');
    assert_eq(p.stay_awake.peek(), false);
    p.stay_awake.set(true);
    await settle();
    assert_eq([p.stay_awake.peek(), host.service_requests('power')], [true, ['stay_awake on']]);
    p.stay_awake.set(false);
    await settle();
    assert_eq([p.stay_awake.peek(), host.service_requests('power')], [false, ['stay_awake off']]);
    assert_eq(thrown(() => p.stay_awake.set(/** @type {any} */ ('yes'))).message.length > 0, true);
});

test("logind's permissions are a record and its actions resolve", async () => {
    host.fake_service('power', { logind: true, profiles: PROFILES, can: { hibernate: false } });
    const p = svc.power;
    assert_eq(p.can.peek(), { suspend: true, hibernate: false, reboot: true, power_off: true });
    host.service_requests('power');
    await p.lock();
    await p.power_off();
    assert_eq(host.service_requests('power'), ['lock', 'power_off']);
});

test("the power menu's header: the uptime and the user's full name", async () => {
    const { full_name, uptime_text } = await import('lunebar:/builtins/power_menu.js');
    assert_eq(
        [uptime_text('300.5 900.1'), uptime_text('15000.0 1'), uptime_text('280000 1')],
        ['up 5m', 'up 4h 10m', 'up 3d 5h'],
    );
    assert_eq(uptime_text(null), null);
    assert_eq(full_name('ada:x:1000:1000:Ada Lovelace,,,:/home/ada:/bin/zsh\n'), 'Ada Lovelace');
    assert_eq(full_name('ada:x:1000:1000::/home/ada:/bin/zsh'), 'ada', 'no GECOS: the login');
    assert_eq(full_name(''), null);
});

test('the tooltip summary', () => {
    const charge = {
        percent: 54,
        state: 'discharging',
        on_battery: true,
        time_to_empty: 7800,
        time_to_full: null,
        rate: null,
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
    assert_eq(summary({ ...charge, time_to_empty: null }), 'Battery 54% · on battery');
});

test("a peripheral's tooltip shows its model as it is", () => {
    const headset = {
        id: '/hs',
        kind: 'headset',
        name: 'B&O <H9>',
        percent: 40,
        state: 'charging',
    };
    host.fake_service('battery', { on_battery: false, display: null, devices: [headset] });
    assert_eq(device_tooltip(svc.battery.devices.peek()[0]), 'B&O <H9> 40% · charging');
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

test('cycle steps tolerate choices that are not a list', () => {
    assert_eq(
        [next(null, 'a'), next(undefined, null), stepped('abc', 'a', 'up')],
        [null, null, null],
    );
    assert_eq(stepped([], 'a', 'up'), null);
});

await run();
