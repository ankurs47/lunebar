// `w.panel` (widgets.md, "Parts"; dropdowns.md): a dropdown's shell. A header, the status as a
// wrapping line under it, the body in a scrolled window of its own, then a footer; as a dropdown's
// root, the header, status and footer stay put while the body scrolls. While no body item is
// visible it shows its empty state instead.

import { is_plain_object } from '../../core/util.js';
import { current_owner } from '../../reactive/owner.js';
import { list_of, one_of, text } from '../../validate/checks.js';
import { column, row } from '../primitives/box.js';
import { icon_check } from '../primitives/icon.js';
import { scroll } from '../primitives/scroll.js';
import { ChildVisibility } from '../runtime/child_visibility.js';
import { define_widget } from '../runtime/define.js';
import { dropdown_of } from '../runtime/mount.js';
import { is_dynamic } from '../runtime/props.js';
import { check_status } from '../runtime/status.js';
import { status_line } from '../runtime/status_line.js';
import { collapsing } from './collapsing.js';
import { empty as empty_widget } from './empty.js';
import { header } from './header.js';
import { child } from './text.js';

/**
 * `empty`: what `w.empty` takes, as one object; the icon, title and note may be signals or
 * functions.
 *
 * @typedef {import('../../reactive/signal.js').Signal<string | number | null>
 *   | (() => string | number | null) | string | number | null} EmptyText
 * @typedef {{
 *   icon?: import('../../icons/icon.js').IconRef | string | null
 *     | import('../../reactive/signal.js').Signal<import('../../icons/icon.js').IconRef | string | null>
 *     | (() => import('../../icons/icon.js').IconRef | string | null),
 *   title?: EmptyText,
 *   note?: EmptyText,
 *   action?: import('../runtime/blueprint.js').Child,
 * }} Empty
 */

/** What each `empty` field takes, as `w.empty` does. */
const EMPTY_FIELDS = /** @type {Record<string, import('../../validate/checks.js').Check>} */ ({
    icon: icon_check,
    title: text,
    note: text,
    action: child,
});

/**
 * `empty`'s check, its fields included, so a bad one throws at the `w.panel` call.
 *
 * @type {import('../../validate/checks.js').Check<Empty>}
 */
const empty_check = (v) => {
    if (!is_plain_object(v)) return 'an object { icon, title, note, action }';
    for (const [k, field] of Object.entries(v)) {
        const check = EMPTY_FIELDS[k];
        if (!check) return 'an object { icon, title, note, action }';
        const expected = field === undefined || is_dynamic(field) ? null : check(field);
        if (expected) return `'${k}' as ${expected}`;
    }
    return null;
};

/** `w.panel({ title, subtitle, icon, actions, status, width, body, empty, footer })`. */
export const panel = define_widget('panel', {
    options: {
        title: text,
        subtitle: text,
        icon: icon_check,
        actions: list_of(child, 'a list of widgets'),
        status: check_status,
        width: one_of('sm', 'md', 'lg'),
        body: child,
        empty: empty_check,
        footer: child,
    },
    fixed: ['actions', 'status', 'width', 'body', 'empty', 'footer'],
    render(_content, options) {
        const { status, width = 'md', footer } = options;
        const owner = current_owner();
        const shown = new ChildVisibility(owner);
        return column(
            [
                top(options),
                status !== undefined && status_line(status),
                body(options.body, shown, dropdown_of(owner)?.max_height ?? null),
                options.empty !== undefined && empty_state(options.empty, shown),
                footer != null && column([footer], { class: 'panel_footer' }),
            ],
            { class: `width-${width}` },
        );
    },
});

/**
 * The header, with the actions trailing; none when it has nothing to show.
 *
 * @param {Record<string, any>} options
 */
function top({ title, subtitle, icon, actions }) {
    const trailing = actions?.length ? row(actions, { class: 'actions', gap: 'xs' }) : undefined;
    if ([title, subtitle, icon, trailing].every((v) => v === undefined)) return null;
    return header(title ?? null, { subtitle, icon, trailing });
}

/**
 * The body's items in a scrolled window, hidden while none is visible.
 *
 * @param {unknown} items
 * @param {ChildVisibility} shown
 * @param {number | null} max_height
 */
function body(items, shown, max_height) {
    const children = items == null ? [] : Array.isArray(items) ? items : [items];
    return scroll(collapsing(children, { class: 'panel_body', tracker: shown }), {
        class: 'panel_scroll',
        max_height: max_height ?? undefined,
        visible: shown.has_visible,
    });
}

/**
 * `w.empty` from `empty`, shown while no body item is.
 *
 * @param {Empty} empty
 * @param {ChildVisibility} shown
 */
function empty_state({ icon, title, note, action }, shown) {
    const args = /** @type {[any, any, any]} checked by w.empty */ ([
        icon,
        title,
        { note, action, visible: () => !shown.has_visible.get() },
    ]);
    return empty_widget(...args);
}
