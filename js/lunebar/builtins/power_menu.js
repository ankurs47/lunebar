// `w.power_menu` (builtins.md): a power button whose dropdown (`bar.dropdowns.power_menu`) shows
// the user, the host and the uptime over the session's actions (lock, suspend) and the system's
// (log out, restart, shut down). The system's run on a second click within 3 s (`bar.arming`).
// `commands` runs a command in place of an action's built-in one: detached, as a click's command
// is, so closing the dropdown doesn't stop it.

import {
    action,
    arming,
    caps,
    check,
    derive,
    dropdown,
    exec,
    hostname,
    icon,
    poll,
    read,
    spawn,
    svc,
    w,
} from '../index.js';
import { service_of, service_with } from './source.js';

/** @typedef {import('../svc.js').PowerService} PowerService */
/** @typedef {import('../async_derive.js').AsyncDerive} AsyncDerive */
/** @typedef {'lock' | 'suspend' | 'logout' | 'reboot' | 'power_off'} Key */
/** @typedef {Partial<Record<Key, string[]>>} Commands */

/**
 * Each action's row; `verb` marks one that needs a second click.
 *
 * @type {Record<Key, { title: string, hint: string, icon: import('../icons/icon.js').IconRef,
 *   verb?: string }>}
 */
const ACTIONS = {
    lock: { title: 'Lock', hint: 'Lock the screen', icon: icon.lock },
    suspend: { title: 'Suspend', hint: 'Sleep, keeping the session', icon: icon.sleep },
    logout: { title: 'Log out', hint: 'End the session', icon: icon.logout, verb: 'log out' },
    reboot: { title: 'Restart', hint: 'Reboot the machine', icon: icon.restart, verb: 'restart' },
    power_off: { title: 'Shut down', hint: 'Power off', icon: icon.power, verb: 'shut down' },
};
const KEYS = /** @type {Key[]} */ (Object.keys(ACTIONS));

/** @param {unknown} v */
function commands_check(v) {
    const expected = `an object of commands by action (${KEYS.join(', ')})`;
    if (typeof v !== 'object' || v === null || Array.isArray(v)) return expected;
    const fine = Object.entries(v).every(([k, c]) => k in ACTIONS && !check.command(c));
    return fine ? null : expected;
}

/** `w.power_menu`'s and `bar.dropdowns.power_menu`'s own options. */
export const OPTIONS = { commands: commands_check, source: service_with('can') };

/** `w.power_menu({ commands, source })`. */
export const power_menu = w.define('power_menu', {
    options: OPTIONS,
    fixed: Object.keys(OPTIONS),
    // The button's tooltip reads them, so the dropdown opens with them known and doesn't grow
    // under the pointer as they arrive.
    setup: () => session(),
    render(_, options, _context, /** @type {Session} */ who) {
        return w.icon(icon.power, {
            tooltip: () =>
                [known(who.user), hostname, known(who.uptime)].filter(Boolean).join(' · '),
            dropdown: w.dropdown(() => power_actions(options, who), { class: 'power_menu' }),
        });
    },
});

/**
 * @typedef {object} Session
 * @property {AsyncDerive} user the user's full name
 * @property {AsyncDerive} uptime `up 3d 4h`, each minute
 */

/** @returns {Session} */
function session() {
    const user = derive(function* () {
        const line = yield exec(['sh', '-c', 'getent passwd "$(id -u)"'], { check: false });
        return full_name(/** @type {{ stdout: string }} */ (line).stdout);
    });
    const uptime = poll(60, function* () {
        return uptime_text(/** @type {string | null} */ (yield read('/proc/uptime')));
    });
    return { user, uptime };
}

/**
 * A derive's text; `null` while pending or failing.
 *
 * @param {AsyncDerive} d
 * @returns {string | null}
 */
function known(d) {
    return d.pending.get() || d.error.get() !== null
        ? null
        : /** @type {string | null} */ (d.get());
}

/**
 * The dropdown's content: who and where over the actions this session may take. Made per open, so
 * it starts disarmed each time.
 *
 * @param {{ commands?: Commands, source?: PowerService }} [options]
 * @param {Session} [who] the bar button's, else its own
 */
export function power_actions({ commands = {}, source } = {}, who = session()) {
    const power = /** @type {PowerService} */ (service_of(source, 'power'));
    const armed = arming();
    /** @param {Key} key */
    const row = (key) => action_row(key, armed, commands, power);
    return w.column(
        [
            w.header(() => known(who.user) ?? hostname, {
                subtitle: () => (known(who.user) ? hostname : ''),
                icon: icon.power,
                // The uptime is a quiet detail, not a badge: plain dim text at the header's end.
                trailing: w.detail(() => known(who.uptime) ?? '', { valign: 'center' }),
            }),
            w.section('Session', [row('lock'), row('suspend')]),
            w.section('System', [row('logout'), row('reboot'), row('power_off')]),
        ],
        { class: 'power_actions', spacing: 6, min_width: 300 },
    );
}

/**
 * A row: its icon, title and hint, busy while its action runs and its failure under it. One that
 * needs a second click shows it in its hint while armed, over a draining line.
 *
 * @param {Key} key
 * @param {import('../arming.js').Arming} armed
 * @param {Commands} commands
 * @param {PowerService} power
 */
function action_row(key, armed, commands, power) {
    const { title, hint, icon: glyph, verb } = ACTIONS[key];
    const run = action(function* () {
        yield start(key, commands, power);
        dropdown.close();
    });
    const is_armed = () => armed.armed.get() === key;
    return w.column(
        [
            w.item({
                icon: glyph,
                title,
                subtitle: () => (is_armed() ? `Click again to ${verb}` : hint),
                busy: run.running,
                error: run.error,
                // The one armed state: on the column as a hook, on the item so its row paints.
                class: { armed: is_armed },
                on_click: () => (verb ? armed.press(key, run) : run()),
            }),
            armed.line(key),
        ],
        {
            class: ['power_action', key, { armed: is_armed }],
            spacing: 0,
            visible: () => allowed(key, commands, power),
        },
    );
}

/**
 * Whether the row is offered: always with a command of its own, else when logind (or, to log out,
 * the compositor) allows it.
 *
 * @param {Key} key
 * @param {Commands} commands
 * @param {PowerService} power
 */
export function allowed(key, commands, power) {
    if (commands[key]) return true;
    if (key === 'logout') return caps.quit;
    if (!power.available.get()) return false;
    if (key === 'lock') return true;
    const can = /** @type {Record<string, boolean> | null} */ (power.can.get());
    return can?.[key] === true;
}

/**
 * Starts the action: its command detached, the compositor's quit, or logind's call.
 *
 * @param {Key} key
 * @param {Commands} commands
 * @param {PowerService} power
 * @returns {Promise<void> | void}
 */
function start(key, commands, power) {
    const command = commands[key];
    if (command) return spawn(command);
    if (key === 'logout') return svc.compositor.quit();
    return power[key]();
}

/**
 * The GECOS full name in a `getent passwd` line, else the login name; `null` without a line.
 *
 * @param {string} line
 */
export function full_name(line) {
    const fields = line.trim().split(':');
    if (fields.length < 5) return null;
    return fields[4].split(',')[0].trim() || fields[0];
}

/**
 * `/proc/uptime`'s first number as `up 3d 4h`, `up 4h 12m` or `up 12m`; `null` without it.
 *
 * @param {string | null} text
 */
export function uptime_text(text) {
    const total = Number.parseFloat(text ?? '');
    if (!Number.isFinite(total)) return null;
    const minutes = Math.floor(total / 60);
    const [d, h, m] = [Math.floor(minutes / 1440), Math.floor(minutes / 60) % 24, minutes % 60];
    if (d > 0) return `up ${d}d ${h}h`;
    return h > 0 ? `up ${h}h ${m}m` : `up ${m}m`;
}
