// `bar.dropdowns.notifications` (builtins.md, "w.notifications"): Lunebar's notification centre,
// for daemons without a panel of their own (mako, dunst). A `w.panel`: a header with the count, a
// DND switch and "Clear all" (on a second click) over the daemon's notifications, newest first,
// under their app's name where an app has several. A row dismisses with its close button and has
// a button per action but the default; a shown one runs its default action on a click, which
// closes the centre, and once it's closed its buttons stay, greyed out. Reads `history` only while
// open.

import { derive, dropdown, format, icon, poll, w } from '../../lunebar/api.js';
import { service_of } from '../source.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').NotificationsService} NotificationsService
 * @typedef {import('../../lunebar/services/notifications/index.js').Entry} Entry
 * @typedef {import('../../lunebar/reactive/signal.js').Signal} Signal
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
    const count = () => /** @type {Entry[]} */ (n.history.get()).length;
    return w.panel({
        class: 'notification_centre',
        title: 'Notifications',
        subtitle: () => (count() > 0 ? `${count()} notification${count() === 1 ? '' : 's'}` : ''),
        icon: () => (n.dnd.get() ? icon.bell_off : icon.bell),
        actions: controls(n, count),
        width: 'lg',
        body: w.each(rows, (/** @type {Record<string, Signal>} */ f) => row(n, f, now), {
            key: 'key',
        }),
        empty: { icon: icon.bell, title: 'No notifications' },
    });
}

/**
 * The DND switch and "Clear all", which asks for a second click.
 *
 * @param {NotificationsService} n
 * @param {() => number} count
 */
function controls(n, count) {
    return [
        w.switch(n.dnd, {
            valign: 'center',
            visible: () => n.can.get().dnd,
            tooltip: () => `Turn do not disturb ${n.dnd.get() ? 'off' : 'on'}`,
        }),
        w.button('Clear all', {
            class: 'clear',
            variant: 'tinted',
            size: 'sm',
            valign: 'center',
            visible: () => n.can.get().dismiss && count() > 0,
            confirm: 'Click again to clear',
            on_click: () => n.clear(),
        }),
    ];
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
    for (const e of entries) {
        const mine = by_app.get(e.app) ?? [];
        mine.push(e);
        by_app.set(e.app, mine);
    }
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
        return w.caption(() => String(f.app.get()) || 'Unknown app', { xalign: 0 });
    }
    return note(n, f, now);
}

/**
 * A notification's card (`w.message`): its icon, summary, time and body, a dismiss button, and
 * its actions while shown. The urgency is its tone, kept as a class for overrides.
 *
 * @param {NotificationsService} n
 * @param {Record<string, Signal>} f
 * @param {Signal} now
 */
function note(n, f, now) {
    const id = /** @type {number} */ (f.id.peek());
    /** @returns {{ key: string, label: string }[]} its actions while it can run them */
    const actions = () => (n.can.get().actions ? f.actions.get() : []);
    // Shown either way, so a card keeps its layout; usable only while the daemon shows it.
    const usable = () => f.live.get() === true;
    // Running one hands over to the app, so the centre closes.
    const invoke = (/** @type {string} */ key) => {
        n.invoke(id, key);
        dropdown.close();
    };
    const others = () =>
        actions()
            .filter((a) => a.key !== 'default')
            .map((a) => ({
                ...a,
                run: () => invoke(a.key),
                tooltip: () => (usable() ? null : EXPIRED),
            }));
    const has_default = () => usable() && actions().some((a) => a.key === 'default');
    return w.message({
        icon: () => app_icon(/** @type {string | null} */ (f.app_icon.get())),
        title: () => String(f.summary.get()),
        body: () => cut(String(f.body.get())),
        time: () => when(f.time.get(), now.get()),
        source: () => (f.grouped.get() ? '' : String(f.app.get())),
        tone: () => (f.urgency.get() === 'critical' ? 'danger' : null),
        emphasis: () => (f.urgency.get() === 'low' ? 'muted' : null),
        actions: others,
        sensitive: usable,
        dismiss: () => n.dismiss(id),
        dismissable: () => n.can.get().dismiss,
        on_click: () => has_default() && invoke('default'),
        class: [f.urgency, { grouped: f.grouped, live: f.live, has_default }],
    });
}

/**
 * A `file://` URI's path, percent-decoded; as it is when malformed (the app sends it, untrusted).
 *
 * @param {string} path
 */
function file_path(path) {
    try {
        return decodeURI(path);
    } catch {
        return path;
    }
}

/**
 * The app's icon as an icon reference or name: a file's path decoded, else the bell; drawn at
 * icon size by the message (a picture would take the file's).
 *
 * @param {string | null} name
 */
export function app_icon(name) {
    const path = name?.startsWith('file://') ? file_path(name.slice('file://'.length)) : name;
    return path || icon.bell;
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
