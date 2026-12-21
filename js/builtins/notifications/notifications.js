// `w.notifications` (builtins.md): a bell with the unread count as a badge, or a crossed bell in
// do-not-disturb. A click opens the daemon's panel, or Lunebar's centre (its dropdown,
// `bar.dropdowns.notifications`) for a daemon without one; a right click toggles DND; each only
// where the daemon lets Lunebar (`can`). `.new` for 400 ms after the count rises, for a CSS
// bounce. Hidden while no supported daemon runs.

import { check, effect, icon, sleep, state, w } from '../../lunebar/api.js';
import { service_of, service_with } from '../source.js';
import { notification_centre } from './centre.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').NotificationsService} NotificationsService
 * @typedef {{ dropdown: { open: () => void } | null }} Self
 */

/** `w.notifications({ badge, source })`. */
export const notifications = w.define('notifications', {
    options: { badge: check.boolean, source: service_with('count') },
    fixed: ['badge', 'source'],
    render(_, { badge = true, source }) {
        const n = /** @type {NotificationsService} */ (service_of(source, 'notifications'));
        const unread = () => n.count.get() > 0;
        const bell = () => (n.dnd.get() ? icon.bell_off : icon.bell);
        return w.row(
            [
                w.icon(bell, {
                    // The bell reads the accent while unread, quiet in do-not-disturb.
                    tone: () => (unread() && !n.dnd.get() ? 'accent' : null),
                    emphasis: () => (n.dnd.get() ? 'muted' : null),
                }),
                w.show(
                    () => badge && unread(),
                    w.label(() => badge_text(n.count.get()), {
                        class: 'count',
                        size: 'sm',
                        // The badge dims in do-not-disturb, as the bell does.
                        emphasis: () => (n.dnd.get() ? 'muted' : 'strong'),
                    }),
                ),
            ],
            {
                // `.swaync`, ...; a custom source may have no `daemon`. `.new` stays a hook, for
                // a CSS bounce in a user's own stylesheet.
                class: [{ unread, dnd: n.dnd, new: rising(n) }, ...(n.daemon ? [n.daemon] : [])],
                visible: n.available,
                tooltip: tooltip(n),
                on_click: (/** @type {Self} */ self) => open_panel(n, self),
                on_right_click: () => toggle_dnd(n),
                // Opened by the click, for a daemon without a panel of its own.
                dropdown: w.dropdown(() => notification_centre({ source: n }), {
                    button: 'none',
                    class: 'notifications',
                }),
            },
        );
    },
});

/**
 * A click: Lunebar's centre where the daemon lists its notifications, else its panel. An open
 * centre closes on any click outside it, its anchor's included.
 *
 * @param {NotificationsService} n
 * @param {Self} [self]
 */
export function open_panel(n, self) {
    const { panel, history } = n.can.peek();
    if (history && self?.dropdown) self.dropdown.open();
    else if (panel) n.toggle_panel();
}

/**
 * A right click: DND on or off, where the daemon lets Lunebar.
 *
 * @param {NotificationsService} n
 */
export function toggle_dnd(n) {
    if (n.can.peek().dnd) n.dnd.set(!n.dnd.peek());
}

/** @param {number} count */
export const badge_text = (count) => (count > 99 ? '99+' : String(count));

/**
 * True for 400 ms after the count rises.
 *
 * @param {NotificationsService} n
 */
function rising(n) {
    const fresh = state(false);
    /** @type {number | null} */
    let last = null;
    effect(function* () {
        const count = n.count.get();
        const rose = last !== null && count > last;
        last = count;
        yield sleep(0);
        fresh.set(rose);
        if (!rose) return;
        yield sleep(0.4);
        fresh.set(false);
    });
    return fresh;
}

/**
 * The structured tooltip: the count, or do not disturb with the unread count; what a click and a
 * right click do, where the daemon lets Lunebar. A history-only daemon (mako, dunst) opens
 * Lunebar's center, so a click does something there too.
 *
 * @param {NotificationsService} n
 */
export function tooltip(n) {
    const count = () => n.count.get();
    return {
        title: () => (n.dnd.get() ? 'Do not disturb' : plural(count())),
        detail: () => (n.dnd.get() && count() > 0 ? `${count()} unread` : null),
        hints: {
            click: () =>
                n.can.get().panel || n.can.get().history ? 'open the notifications' : null,
            right_click: () =>
                n.can.get().dnd ? `turn do not disturb ${n.dnd.get() ? 'off' : 'on'}` : null,
        },
    };
}

/** @param {number} count */
const plural = (count) => (count === 1 ? '1 notification' : `${count} notifications`);
