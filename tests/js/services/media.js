// svc.media (services.md) over a fake MPRIS backend: players, the current one, the position feed
// leased while read, controls and writes reaching the players, and the widget's helpers.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, reading, run, settle, test, thrown } from '../harness.js';

const PLAYERS = [
    {
        id: 'a',
        name: 'Spotify',
        status: 'playing',
        title: 'Song',
        artist: 'Band',
        length: 100,
        position: 10,
    },
    { id: 'b', name: 'Firefox', status: 'paused', title: 'Video', repeat: 'none' },
];

host.fake_service('media', { players: PLAYERS });
const { svc } = await import('lunebar');
const { summary, cover_of, next_repeat } = await import('lunebar:/builtins/media.js');
host.service_configure('media', { linger: 0 });

test('the current player and its fields', () => {
    const player = /** @type {any} */ (svc.media.player.peek());
    assert_eq([player.id, player.title.peek(), player.status.peek()], ['a', 'Song', 'playing']);
    assert_eq(svc.media.players.peek().length, 2);
});

test('the position feed runs while read and counts on', async () => {
    assert_eq(host.service_following('media').position, false);
    /** @type {unknown} */
    let position = null;
    const stop = reading(() => {
        position = svc.media.position.get();
    });
    await settle();
    assert_eq(host.service_following('media'), { players: true, position: true });
    assert_eq(/** @type {number} */ (position) >= 10, true);
    stop();
    await settle();
    assert_eq(host.service_following('media').position, false);
});

test('controls act on the current player or the one named', async () => {
    host.service_requests('media');
    svc.media.play_pause();
    svc.media.players.peek()[1].next();
    assert_eq(host.service_requests('media').length, 2);
    host.fake_service('media', { players: [] });
    assert_eq(thrown(() => svc.media.pause()).message, 'media: no player');
    host.fake_service('media', { players: PLAYERS });
});

test('writes reach the player', () => {
    host.service_requests('media');
    svc.media.players.peek()[0].volume.set(30);
    svc.media.position.set(50);
    assert_eq(host.service_requests('media').length, 2);
});

test('the widget helpers', () => {
    assert_eq(summary('Song', 'Band', 'Spotify'), 'Band - Song');
    assert_eq(summary(null, null, 'Spotify'), 'Spotify');
    assert_eq(cover_of('file:///tmp/a.png'), 'file:///tmp/a.png');
    assert_eq(cover_of('https://x/y.png'), null);
    assert_eq(
        [next_repeat('none'), next_repeat('playlist'), next_repeat('track')],
        ['playlist', 'track', 'none'],
    );
});

await run();
