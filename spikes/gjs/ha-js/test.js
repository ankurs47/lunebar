import GLib from 'gi://GLib';
import {HomeAssistant} from './services/home-assistant.js';
import {startMockHa} from './mock-ha.js';

const loop = new GLib.MainLoop(null, false);
const t0 = GLib.get_monotonic_time();
const log = s => print(`${((GLib.get_monotonic_time() - t0) / 1000).toFixed(0).padStart(5)} ms  ${s}`);
const sleep = ms => new Promise(r => GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => { r(); return GLib.SOURCE_REMOVE; }));

const mock = startMockHa(18123, 'secret-token');
const ha = new HomeAssistant({
    url: 'ws://127.0.0.1:18123/api/websocket',
    token: 'secret-token',
    watch: ['light.desk', 'light.living_room', 'sensor.washer_time_remaining'],
});

ha.connect('notify::available', () => log(`available = ${ha.available}`));
ha.entities.connect('items-changed', (_m, pos, removed, added) => log(`entities changed at ${pos}: -${removed} +${added}`));

(async () => {
    await sleep(200);
    log(`entities: ${[...ha.entities].map(e => `${e.id}=${e.state}`).join(', ')}`);

    const desk = ha.entity('light.desk');
    desk.connect('notify::state', e => log(`notify: ${e.name} is ${e.state}`));
    const washer = ha.entity('sensor.washer_time_remaining');
    let ticks = 0;
    washer.connect('notify::state', () => ticks++);

    await ha.toggle('light.desk');
    log('await ha.toggle(light.desk) resolved');
    try { await ha.toggle('light.missing'); } catch (e) { log(`await ha.toggle(light.missing) threw: ${e.message}`); }

    await sleep(1000);
    log(`washer notified ${ticks} times, now ${washer.state} min (the living room light never woke this handler)`);

    log('server drops the connection');
    mock.dropAll();
    await sleep(1500);
    log(`after reconnect: desk=${ha.entity('light.desk').state}, washer=${ha.entity('sensor.washer_time_remaining').state}, entities=${ha.entities.get_n_items()}`);
    loop.quit();
})().catch(e => { logError(e); loop.quit(); });
loop.run();
