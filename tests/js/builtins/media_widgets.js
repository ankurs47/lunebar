// w.media and its dropdown (builtins.md) over a fake MPRIS backend: the text, hidden without a
// player, and a dropdown that survives its player going. Needs a display, so it skips (exit 77)
// without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, needs_display, run, settle, test } from '../harness.js';

needs_display();

const SONG = { id: 'a', name: 'Spotify', status: 'playing', title: 'Song', artist: 'Band' };

host.fake_service('media', { players: [SONG] });
const { dropdowns, w } = await import('lunebar');
const { cover_of } = await import('lunebar:/builtins/media.js');
const { assert_frees, on_bar, opened, texts, with_class } = await import('../tree.js');

test('the bar shows artist and title, and hides without a player', async () => {
    host.fake_service('media', { players: [SONG] });
    await settle();
    const widget = on_bar(w.media({ name: 'a' }));
    assert_eq([widget().visible, texts(widget())], [true, ['Band - Song']]);
    host.fake_service('media', { players: [] });
    await settle();
    assert_eq(widget().visible, false);
});

test('the tooltip: the track, then artist, album and player; the player alone without one', async () => {
    host.fake_service('media', { players: [{ ...SONG, album: 'Record' }] });
    await settle();
    const widget = on_bar(w.media({ name: 'f' }));
    const hints = 'Click to see the player · middle-click to play or pause';
    assert_eq(widget().tooltip, `Song · Band · Record · Spotify\n${hints}`);
    host.fake_service('media', { players: [{ id: 'a', name: 'Spotify', status: 'paused' }] });
    await settle();
    assert_eq(widget().tooltip, `Spotify\n${hints}`);
});

test('shuffle and repeat show the selected state, never .on', async () => {
    host.fake_service('media', { players: [{ ...SONG, shuffle: true, repeat: 'none' }] });
    await settle();
    const card = opened(() => dropdowns.media());
    const controls = with_class(card.tree(), 'controls')[0].children;
    assert_eq(
        controls.some((c) => c.classes.includes('on')),
        false,
    );
    assert_eq(controls.filter((c) => c.classes.includes('selected')).length, 1, 'shuffle only');
    card.dispose();
});

test('the bar text is muted while not playing; the dropdown is not', async () => {
    host.fake_service('media', { players: [{ ...SONG, status: 'paused' }] });
    await settle();
    const widget = on_bar(w.media({ name: 'b' }));
    const muted = () => with_class(widget(), 'emphasis-muted').length;
    assert_eq(muted(), 1);
    const card = opened(() => dropdowns.media());
    assert_eq(with_class(card.tree(), 'emphasis-muted').length, 0);
    host.fake_service('media', { players: [SONG] });
    await settle();
    assert_eq(muted(), 0);
    card.dispose();
});

test('the dropdown builds, and its controls are inert, with no player', async () => {
    host.fake_service('media', { players: [] });
    await settle();
    assert_eq(cover_of(/** @type {any} */ (undefined)), null);
    const card = opened(() => dropdowns.media());
    card.tree();
    host.fake_service('media', { players: [SONG] });
    await settle();
    host.fake_service('media', { players: [] });
    await settle();
    card.tree();
    card.dispose();
});

test('the widget and its dropdown free everything', async () => {
    host.fake_service('media', { players: [SONG] });
    await assert_frees(() => w.media());
    await assert_frees(() => dropdowns.media());
});

await run();
