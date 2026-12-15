// w.media and its dropdown (builtins.md) over a fake MPRIS backend: the text, hidden without a
// player, and a dropdown that survives its player going. Needs a display, so it skips (exit 77)
// without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, settle, test } from './harness.js';

needs_display();

const SONG = { id: 'a', name: 'Spotify', status: 'playing', title: 'Song', artist: 'Band' };

host.fake_media({ players: [SONG] });
const { dropdowns, w } = await import('lunebar');
const { cover_of } = await import('lunebar:/lunebar/builtins/media.js');
const { assert_frees, on_bar, opened, texts } = await import('./tree.js');

test('the bar shows artist and title, and hides without a player', async () => {
    host.fake_media({ players: [SONG] });
    await settle();
    const widget = on_bar(w.media({ name: 'a' }));
    assert_eq([widget().visible, texts(widget())], [true, ['Band - Song']]);
    host.fake_media({ players: [] });
    await settle();
    assert_eq(widget().visible, false);
});

test('the dropdown builds, and its controls are inert, with no player', async () => {
    host.fake_media({ players: [] });
    await settle();
    assert_eq(cover_of(/** @type {any} */ (undefined)), null);
    const card = opened(() => dropdowns.media());
    card.tree();
    host.fake_media({ players: [SONG] });
    await settle();
    host.fake_media({ players: [] });
    await settle();
    card.tree();
    card.dispose();
});

test('the widget and its dropdown free everything', async () => {
    host.fake_media({ players: [SONG] });
    await assert_frees(() => w.media());
    await assert_frees(() => dropdowns.media());
});

await run();
