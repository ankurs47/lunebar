// The taskbar's `app_menu` dropdown (builtins.md, `w.taskbar`): the app's name and window count;
// its windows, each with its workspace, "bring here" and ×; "New window" and the app's desktop
// actions; closing all its windows. It goes with its icon, so it closes when the app's last
// window does.
import { apps } from '../apps.js';
import { effect } from '../effect.js';
import { icon } from '../icons/icon.js';
import { on_cleanup } from '../owner.js';
import { report } from '../report.js';
import { Derive, State } from '../signal.js';
import { AbortError } from '../task.js';
import { column, row } from '../widgets/box.js';
import { show } from '../widgets/branch.js';
import { button } from '../widgets/button.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { app_icon, title_of } from './windows.js';

/**
 * @typedef {import('../svc.js').Window} Window
 * @typedef {import('../svc.js').Workspace} Workspace
 * @typedef {import('../apps.js').App} Entry
 * @typedef {import('../widgets/dropdown.js').Handle} Handle
 *
 * @typedef {object} Menu what every app's menu on a bar shares
 * @property {Record<string, any>} compositor the service the windows come from
 * @property {import('../signal.js').Signal} here the id of the bar's output's active workspace
 * @property {boolean} can_move windows can be moved: "bring here"
 */

/** An app's own action that replaces the plain "New window". */
const NEW_WINDOW = /^new window$/i;

/**
 * The desktop entry of the app `app_id` names once it's found, null until then and when there is
 * none; looked up again when the id changes (a window can set it after it opens).
 *
 * @param {() => string} app_id
 * @returns {State}
 */
export function app_entry(app_id) {
    const entry = new State(/** @type {Entry | null} */ (null));
    // Each run's lookup ends with it, so a stale one never lands; an effect can't set signals
    // while it runs, so the old entry goes in its cleanup.
    effect(() => {
        on_cleanup(() => entry.set(null));
        const id = app_id();
        if (id === '') return;
        apps.lookup(id).then(
            (e) => entry.set(e),
            (e) => e instanceof AbortError || report(e, 'the app lookup'),
        );
    });
    return entry;
}

/**
 * The menu of `app`, given its fields as signals (`w.each`).
 *
 * @param {Record<string, any>} app
 * @param {State} entry its desktop entry
 * @param {Menu} menu
 * @param {Handle} dd
 */
export function app_menu(app, entry, menu, dd) {
    const windows = /** @type {import('../signal.js').Signal} */ (app.windows);
    const window_row = (/** @type {Window} */ win) => window_item(win, menu, dd);
    return column(
        [
            header(app, entry),
            column(
                [
                    label('Windows', { class: 'caption', xalign: 0 }),
                    column([each(windows, window_row)], { class: 'windows' }),
                ],
                { class: 'app_section' },
            ),
            column(
                [
                    show(entry, (/** @type {unknown} */ _, /** @type {State} */ s) =>
                        launchers(s, dd),
                    ),
                    close_all(windows, dd),
                ],
                { class: 'app_section actions' },
            ),
        ],
        { class: 'app_menu' },
    );
}

/**
 * The app's icon, name and window count.
 *
 * @param {Record<string, any>} app
 * @param {State} entry
 */
function header(app, entry) {
    const count = () => {
        const n = app.windows.get().length;
        return `${n} window${n === 1 ? '' : 's'}`;
    };
    const name = () => entry.get()?.name ?? app.app_id.get();
    return row(
        [
            app_icon(() => app.app_id.get()),
            column([
                label(name, { class: 'title', xalign: 0 }),
                label(count, { class: 'subtitle', xalign: 0 }),
            ]),
        ],
        { class: 'header' },
    );
}

/**
 * One window: its title, which focuses it; its workspace; "bring here"; ×.
 *
 * @param {Window} win
 * @param {Menu} menu
 * @param {Handle} dd
 */
function window_item(win, { compositor, here, can_move }, dd) {
    const workspace = new Derive(() => {
        const list = /** @type {Workspace[]} */ (compositor.workspaces?.get() ?? []);
        return list.find((ws) => ws.id === win.workspace.get()) ?? null;
    });
    const is_here = () => win.workspace.get() !== null && win.workspace.get() === here.get();
    const chip = () => {
        const ws = workspace.get();
        return ws ? (ws.name.get() ?? String(ws.index.get())) : '';
    };
    const bring = () =>
        then_close(dd, () => {
            const target = here.peek();
            if (target !== null) win.move_to(target);
        });
    return row(
        [
            button(
                label(() => title_of(win), { max_chars: 40, xalign: 0 }),
                {
                    class: 'title',
                    hexpand: true,
                    on_click: () => then_close(dd, () => win.focus()),
                },
            ),
            label(chip, {
                class: { workspace: true, here: is_here },
                visible: () => chip() !== '',
            }),
            show(
                () => can_move && here.get() !== null && !is_here(),
                button(icon_widget(icon.bring_here), {
                    class: 'bring_here',
                    tooltip: 'Bring to this workspace',
                    on_click: bring,
                }),
            ),
            button(icon_widget(icon.close), {
                class: 'close',
                tooltip: 'Close window',
                on_click: () => win.close(),
            }),
        ],
        { class: { window: true, focused: win.focused } },
    );
}

/**
 * "New window", unless the app has its own, and the app's desktop actions.
 *
 * @param {State} entry_signal the entry, once found
 * @param {Handle} dd
 */
function launchers(entry_signal, dd) {
    const entry = /** @type {Entry} */ (entry_signal.peek());
    const own_new_window = entry.actions.some((a) => NEW_WINDOW.test(a.name));
    const item = (
        /** @type {string} */ text,
        /** @type {import('../icons/icon.js').IconRef} */ i,
        /** @type {() => void} */ run,
    ) =>
        button([icon_widget(i), label(text, { xalign: 0 })], {
            class: 'action',
            on_click: () => then_close(dd, run),
        });
    return column([
        ...(own_new_window ? [] : [item('New window', icon.new_window, () => entry.launch())]),
        ...entry.actions.map((a) => item(a.name, icon.new_window, () => entry.launch_action(a.id))),
    ]);
}

/**
 * "Close window", or "Close all *n* windows".
 *
 * @param {import('../signal.js').Signal} windows
 * @param {Handle} dd
 */
function close_all(windows, dd) {
    const text = () => {
        const n = windows.get().length;
        return n === 1 ? 'Close window' : `Close all ${n} windows`;
    };
    return button([icon_widget(icon.close), label(text, { xalign: 0 })], {
        class: 'action close_all',
        on_click: () =>
            then_close(dd, () => {
                for (const win of /** @type {Window[]} */ (windows.peek())) win.close();
            }),
    });
}

/**
 * Runs `fn`, then closes the menu.
 *
 * @param {Handle} dd
 * @param {() => void} fn
 */
function then_close(dd, fn) {
    fn();
    dd.close();
}
