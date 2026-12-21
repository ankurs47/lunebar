// `w.media` (builtins.md): what's playing, as an icon and "Artist - Title" for the current player.
// A middle click plays or pauses; a click opens the dropdown (`bar.dropdowns.media`): the cover,
// title, artist and album, a seek bar with the times, previous, play or pause, next and the
// shuffle and repeat toggles, and, with several players, a list that plays or pauses each. Hidden
// while no player runs. The position is read only while the dropdown shows. Covers are local
// files (`file://`); a player that serves one over https shows the icon in its place.

import { check, fields, format, icon, w } from '../lunebar/api.js';
import { service_of, service_with } from './source.js';

/**
 * @typedef {import('../lunebar/services/svc.js').MediaService} MediaService
 * @typedef {import('../lunebar/services/svc.js').MediaPlayer} MediaPlayer
 *
 * @typedef {object} MediaOptions
 * @property {object} [source] a service in place of `svc.media`
 */

/** `w.media({ max_chars, source })`. */
export const media = w.define('media', {
    options: { max_chars: check.number, source: service_with('player') },
    fixed: ['max_chars', 'source'],
    render(_, { max_chars = 40, source }) {
        const m = /** @type {MediaService} */ (service_of(source, 'media'));
        const p = fields(m.player);
        return w.row(
            [
                w.icon(() => (p.status.get() === 'playing' ? icon.play : icon.pause)),
                w.label(() => summary(p.title.get(), p.artist.get(), p.name.get()), {
                    max_chars,
                    emphasis: () => (p.status.get() === 'playing' ? null : 'muted'),
                }),
            ],
            {
                class: { playing: () => p.status.get() === 'playing' },
                visible: () => m.player.get() !== null,
                tooltip: media_tooltip(m),
                on_middle_click: () => toggle(m),
                dropdown: w.dropdown(() => media_card({ source }), { class: 'media' }),
            },
        );
    },
});

/**
 * "Artist - Title"; the title alone without an artist; the player's name without a title.
 *
 * @param {string | null} title
 * @param {string | null} artist
 * @param {string | null} name
 */
export function summary(title, artist, name) {
    if (!title) return name ?? '';
    return artist ? `${artist} - ${title}` : title;
}

/**
 * The tooltip: the track as its title, else the player's name; the artist, album and player after
 * it.
 *
 * @param {MediaService} m
 */
function media_tooltip(m) {
    const title = () => m.player.get()?.title.get() || null;
    return {
        title: () => title() ?? m.player.get()?.name.get(),
        detail: () => {
            const p = m.player.get();
            if (!p) return null;
            const parts = [p.artist.get(), p.album.get(), title() && p.name.get()];
            return parts.filter(Boolean).join(' · ') || null;
        },
        hints: { click: 'see the player', middle_click: 'play or pause' },
    };
}

/**
 * Plays or pauses the current player, where there is one.
 *
 * @param {MediaService} m
 */
export function toggle(m) {
    if (m.player.peek() !== null) m.play_pause();
}

/**
 * Runs the control `name` on the current player, if there is one when it's clicked. Not through
 * `fields()`, which decides on first access whether a name is a method and keeps the answer: one
 * made while no player ran would never be a method.
 *
 * @param {MediaService} m
 * @param {'previous' | 'play_pause' | 'next'} name
 */
function act(m, name) {
    m.player.peek()?.[name]();
}

/**
 * The cover's file URI: a local file as it is, `null` for anything a picture can't show yet.
 *
 * @param {string | null} url
 */
export function cover_of(url) {
    return typeof url === 'string' && url.startsWith('file:') ? url : null;
}

/**
 * The dropdown's content.
 *
 * @param {MediaOptions} [options]
 */
export function media_card({ source } = {}) {
    const m = /** @type {MediaService} */ (service_of(/** @type {any} */ (source), 'media'));
    const p = fields(m.player);
    return w.column(
        [
            w.row([cover(p), titles(p)], { gap: 'lg' }),
            seek_bar(m, p),
            controls(m, p),
            players_list(m),
        ],
        { class: 'media', min_width: 300, visible: () => m.player.get() !== null },
    );
}

/** @param {Record<string, any>} p */
function cover(p) {
    const file = () => cover_of(p.art_url.get());
    // A fixed square: the empty base gives the overlay its size, and the picture, whose own size
    // is the image's, is laid over it at that size and cropped to fill it.
    return w.overlay(
        [
            w.row([], { class: 'cover', min_width: COVER_SIZE, min_height: COVER_SIZE }),
            // Built only while there's a cover: `w.image` can't show nothing.
            w.show(
                () => file() !== null,
                w.image(() => file() ?? undefined, { fit: 'cover', class: 'cover' }),
            ),
            w.icon(icon.music, {
                size: 'lg',
                halign: 'center',
                valign: 'center',
                visible: () => file() === null,
            }),
        ],
        { halign: 'start', valign: 'center' },
    );
}

/** The cover's side, in pixels. */
const COVER_SIZE = 72;

/** @param {Record<string, any>} p */
function titles(p) {
    return w.column(
        [
            w.title(() => p.title.get() ?? p.name.get() ?? '', { max_chars: 28 }),
            w.detail(() => p.artist.get() ?? '', {
                max_chars: 28,
                visible: () => !!p.artist.get(),
            }),
            w.caption(() => p.album.get() ?? '', { max_chars: 32, visible: () => !!p.album.get() }),
        ],
        { hexpand: true, valign: 'center', gap: 'xs' },
    );
}

/**
 * The seek bar and the times: setting the slider seeks once, on release.
 *
 * @param {MediaService} m
 * @param {Record<string, any>} p
 */
function seek_bar(m, p) {
    const length = () => p.length.get() ?? 0;
    return w.row(
        [
            w.label(() => format.duration(m.position.get(), { style: 'clock' }), { size: 'sm' }),
            w.slider(m.position, {
                min: 0,
                max: () => Math.max(length(), 1),
                step: 1,
                live: false,
                hexpand: true,
                sensitive: () => p.can.get()?.seek === true && length() > 0,
            }),
            w.label(() => (length() > 0 ? format.duration(length(), { style: 'clock' }) : ''), {
                size: 'sm',
            }),
        ],
        { gap: 'md' },
    );
}

/**
 * @param {MediaService} m
 * @param {Record<string, any>} p
 */
function controls(m, p) {
    const can = (/** @type {string} */ what) => () => p.can.get()?.[what] === true;
    return w.row(
        [
            shuffle_button(p),
            step_button(m, icon.skip_previous, 'previous', 'Previous', can('previous')),
            play_button(m, p, can),
            step_button(m, icon.skip_next, 'next', 'Next', can('next')),
            repeat_button(p),
        ],
        { halign: 'center', gap: 'md', class: 'controls' },
    );
}

/**
 * A button that calls one of the player's methods.
 *
 * @param {MediaService} m
 * @param {import('../lunebar/icons/icon.js').IconRef} image
 * @param {'previous' | 'next' | 'play_pause'} method
 * @param {string} tooltip
 * @param {() => boolean} sensitive
 */
function step_button(m, image, method, tooltip, sensitive) {
    return w.button(w.icon(image), { sensitive, tooltip, on_click: () => act(m, method) });
}

/** @param {Record<string, any>} p */
function shuffle_button(p) {
    return w.button(w.icon(icon.shuffle), {
        class: { selected: () => p.shuffle.get() === true },
        visible: () => p.shuffle.get() != null,
        tooltip: 'Shuffle',
        on_click: () => p.shuffle.set(p.shuffle.get() !== true),
    });
}

/**
 * @param {MediaService} m
 * @param {Record<string, any>} p
 * @param {(what: string) => () => boolean} can
 */
function play_button(m, p, can) {
    const playing = () => p.status.get() === 'playing';
    return w.button(
        w.icon(() => (playing() ? icon.pause : icon.play)),
        {
            sensitive: () => (playing() ? can('pause')() : can('play')()),
            class: 'play',
            tooltip: () => (playing() ? 'Pause' : 'Play'),
            on_click: () => act(m, 'play_pause'),
        },
    );
}

/** @param {Record<string, any>} p */
function repeat_button(p) {
    return w.button(
        w.icon(() => (p.repeat.get() === 'track' ? icon.repeat_once : icon.repeat)),
        {
            class: { selected: () => (p.repeat.get() ?? 'none') !== 'none' },
            visible: () => p.repeat.get() != null,
            tooltip: () => `Repeat: ${p.repeat.get() ?? 'none'}`,
            on_click: () => p.repeat.set(next_repeat(p.repeat.get())),
        },
    );
}

const REPEATS = /** @type {const} */ (['none', 'playlist', 'track']);

/**
 * The repeat mode a click on the button goes to: none, the playlist, the track, round.
 *
 * @param {string | null} repeat
 */
export function next_repeat(repeat) {
    const at = REPEATS.indexOf(/** @type {any} */ (repeat));
    return REPEATS[(at + 1) % REPEATS.length];
}

/**
 * With more than one player, each with its title; a click plays or pauses it, and the one that
 * starts playing becomes the current player.
 *
 * @param {MediaService} m
 */
function players_list(m) {
    return w.section('Players', [w.each(m.players, player_row)], {
        visible: () => m.players.get().length > 1,
    });
}

/** @param {MediaPlayer} player */
function player_row(player) {
    return w.button(
        w.row(
            [
                w.icon(() => (player.status.get() === 'playing' ? icon.play : icon.pause)),
                w.label(() => summary(player.title.get(), player.artist.get(), player.name.get()), {
                    xalign: 0,
                    hexpand: true,
                    max_chars: 30,
                }),
                w.label(() => player.name.get(), { emphasis: 'dim', size: 'sm' }),
            ],
            { gap: 'md' },
        ),
        {
            tooltip: () => (player.status.get() === 'playing' ? 'Pause' : 'Play'),
            on_click: () => player.play_pause(),
        },
    );
}
