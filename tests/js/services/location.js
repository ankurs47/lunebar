// svc.location (services.md) over a fake backend: its fields, "no location", and the feed run
// only while read.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, reading, run, settle, test } from '../harness.js';

host.fake_service('location', {
    latitude: 48.1,
    longitude: 11.6,
    accuracy: 3000,
    source: 'geoclue',
});
const { svc } = await import('lunebar');
host.service_configure('location', { linger: 0 });

test('the feed runs while read and follows the fix', async () => {
    assert_eq(host.service_following('location'), false);
    /** @type {unknown[]} */
    let seen = [];
    const stop = reading(() => {
        const l = svc.location;
        seen = [l.available.get(), l.latitude.get(), l.accuracy.get(), l.source.get()];
    });
    await settle();
    assert_eq([host.service_following('location'), seen], [true, [true, 48.1, 3000, 'geoclue']]);
    host.fake_service('location', { latitude: 52.5, longitude: 13.4, source: 'time_zone' });
    await settle();
    assert_eq(seen, [true, 52.5, null, 'time_zone']);
    stop();
    await settle();
    assert_eq(host.service_following('location'), false);
});

test('no location is unavailable with null fields', () => {
    host.fake_service('location', null);
    const l = svc.location;
    assert_eq(
        [l.available.peek(), l.latitude.peek(), l.longitude.peek(), l.source.peek()],
        [false, null, null, null],
    );
});

await run();
