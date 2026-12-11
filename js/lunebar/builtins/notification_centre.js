// `bar.dropdowns.notifications` (builtins.md, "w.notifications"): Lunebar's notification centre,
// for daemons without a panel of their own (mako, dunst). A header with the count, a DND switch
// and "Clear all" over the daemon's notifications, newest first, under their app's name where an
// app has several. A row dismisses with its close button and has a button per action but the
// default; a shown one runs its default action on a click, and once it's closed its buttons stay,
// greyed out. Reads `history` only while open.

import { derive, format, icon, poll, w } from '../index.js';
import { service_of } from './source.js';

/**
 * @typedef {import('../svc.js').NotificationsService} NotificationsService
 * @typedef {import('../notifications.js').Entry} Entry
 * @typedef {import('../signal.js').Signal} Signal
 *
 * @typedef {{ key: string, kind: 'app', app: string }} AppRow
 * @typedef {{ key: string, kind: 'note', grouped: boolean } & Entry} NoteRow
 */

/** An action's tooltip once its notification closed. */
const EXPIRED = 'No longer available: the app stopped listening when the notification closed';

/** A body's length before it's cut, about two lines. */
const BODY_CHARS = 140;

/**
 * The centre.
 *
 * @param {{ source?: NotificationsService }} [options]
 */
export function notification_centre({ source } = {}) {
    const n = /** @type {NotificationsService} */ (service_of(source, 'notifications'));
    const rows = derive(() => grouped(/** @type {Entry[]} */ (n.history.get())));
    const now = poll(30, () => Date.now());
    return w.column(
        [
            header(n),
            w.list(rows, (/** @type {Record<string, Signal>} */ f) => row(n, f, now), {
                key: 'key',
                empty: 'No notifications',
            }),
        ],
        { class: 'notification_centre' },
    );
}

/**
 * The count, the DND switch and "Clear all".
 *
 * @param {NotificationsService} n
 */
function header(n) {
    const count = () => /** @type {Entry[]} */ (n.history.get()).length;
    return w.header('Notifications', {
        icon: () => (n.dnd.get() ? icon.bell_off : icon.bell),
        pill: () => (count() > 0 ? String(count()) : ''),
        trailing: w.row([
            w.switch(n.dnd, {
                valign: 'center',
                visible: () => n.can.get().dnd,
                tooltip: () => `Turn do not disturb ${n.dnd.get() ? 'off' : 'on'}`,
            }),
            w.button('Clear all', {
                class: 'clear',
                valign: 'center',
                visible: () => n.can.get().dismiss && count() > 0,
                on_click: () => n.clear(),
            }),
        ]),
    });
}

/**
 * The rows: each app with several notifications gets a heading over them; order stays newest
 * first, an app's group where its newest is.
 *
 * @param {Entry[]} entries
 * @returns {(AppRow | NoteRow)[]}
 */
export function grouped(entries) {
    /** @type {Map<string, Entry[]>} */
    const by_app = new Map();
    for (const e of entries) by_app.set(e.app, [...(by_app.get(e.app) ?? []), e]);
    return [...by_app].flatMap(([app, list]) => {
        const several = list.length > 1;
        /** @type {(AppRow | NoteRow)[]} */
        const notes = list.map((e) => ({
            ...e,
            key: `note ${e.id}`,
            kind: 'note',
            grouped: several,
        }));
        return several ? [{ key: `app ${app}`, kind: 'app', app }, ...notes] : notes;
    });
}

/**
 * A row, by its kind (part of its key, so fixed).
 *
 * @param {NotificationsService} n
 * @param {Record<string, Signal>} f the row's fields
 * @param {Signal} now
 */
function row(n, f, now) {
    if (f.kind.peek() === 'app') {
        return w.label(() => String(f.app.get()) || 'Unknown app', { class: 'app', xalign: 0 });
    }
    return note(n, f, now);
}

/**
 * A notification: its icon, summary, time and body, a close button, and its actions while shown.
 *
 * @param {NotificationsService} n
 * @param {Record<string, Signal>} f
 * @param {Signal} now
 */
function note(n, f, now) {
    const id = /** @type {number} */ (f.id.peek());
    /** @returns {{ key: string, label: string }[]} its actions while it can run them */
    /** @returns {{ key: string, label: string }[]} */
    const actions = () => (n.can.get().actions ? f.actions.get() : []);
    // Shown either way, so a card keeps its layout; usable only while the daemon shows it.
    const usable = () => f.live.get() === true;
    const others = () => actions().filter((a) => a.key !== 'default');
    const has_default = () => usable() && actions().some((a) => a.key === 'default');
    return w.column(
        [
            w.row([
                w.button(
                    w.row([
                        app_icon(/** @type {string | null} */ (f.app_icon.peek())),
                        texts(f, now),
                    ]),
                    {
                        class: ['open', { has_default }],
                        hexpand: true,
                        on_click: () => has_default() && n.invoke(id, 'default'),
                    },
                ),
                w.button(w.icon(icon.close), {
                    class: 'close',
                    valign: 'start',
                    tooltip: 'Dismiss',
                    visible: () => n.can.get().dismiss,
                    on_click: () => n.dismiss(id),
                }),
            ]),
            w.row(
                w.each(
                    others,
                    (/** @type {Record<string, Signal>} */ a) =>
                        w.button(() => String(a.label.get()), {
                            sensitive: usable,
                            tooltip: () => (usable() ? null : EXPIRED),
                            on_click: () => n.invoke(id, String(a.key.peek())),
                        }),
                    { key: 'key' },
                ),
                { class: 'actions', visible: () => others().length > 0 },
            ),
        ],
        { class: ['notification', f.urgency, { grouped: f.grouped, live: f.live }] },
    );
}

/**
 * The app's icon: a theme name or a file, drawn at icon size (a picture would take the file's).
 *
 * @param {string | null} name
 */
function app_icon(name) {
    const path = name?.startsWith('file://') ? decodeURI(name.slice('file://'.length)) : name;
    return w.icon(path || icon.bell, { class: 'app_icon', valign: 'start' });
}

/**
 * The summary and time over the body, cut to about two lines.
 *
 * @param {Record<string, Signal>} f
 * @param {Signal} now
 */
function texts(f, now) {
    const body = () => cut(String(f.body.get()));
    const app = () => (f.grouped.get() ? '' : String(f.app.get()));
    return w.column(
        [
            w.row([
                w.label(() => String(f.summary.get()), {
                    class: 'summary',
                    xalign: 0,
                    hexpand: true,
                    wrap: true,
                }),
                w.label(() => when(f.time.get(), now.get()), { class: 'time', valign: 'start' }),
            ]),
            w.label(body, { class: 'body', xalign: 0, wrap: true, visible: () => body() !== '' }),
            w.label(app, { class: 'source', xalign: 0, visible: () => app() !== '' }),
        ],
        { hexpand: true },
    );
}

/**
 * "5 min ago"; nothing when the time is unknown.
 *
 * @param {unknown} time Unix seconds, or null
 * @param {unknown} now ms since the epoch
 */
function when(time, now) {
    return typeof time === 'number' ? format.ago(time * 1000, Number(now)) : '';
}

/** @param {string} text */
export function cut(text) {
    const flat = text.replace(/\s+/g, ' ').trim();
    return flat.length > BODY_CHARS ? `${flat.slice(0, BODY_CHARS - 1).trimEnd()}…` : flat;
}
