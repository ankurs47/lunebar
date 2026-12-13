// `w.text` and its shorthands (widgets.md, "Primitives"): a label with a role class the text
// primitives style (`display`, `title`, `body`, `detail`, `caption`, `note`). The role is fixed,
// so the shorthands (`w.title`, `w.caption`, ...) bake it in.
import { one_of } from '../checks.js';
import { define } from './blueprint.js';
import { COMMON_PROPS } from './common_props.js';
import { build_label, TEXT_PROPS } from './label.js';
import { fixed } from './props.js';

const ROLES = /** @type {const} */ (['display', 'title', 'body', 'detail', 'caption', 'note']);

/** `w.text(text, { role, markup, max_chars, wrap, xalign })`: a label with a `role` class. */
export const text = define({
    type: 'text',
    content: ['text'],
    props: {
        ...COMMON_PROPS,
        ...TEXT_PROPS,
        role: fixed(one_of(...ROLES)),
    },
    build(bp, mount) {
        return build_label(bp, mount, bp.props.role ? [/** @type {string} */ (bp.props.role)] : []);
    },
});

/**
 * `w.text` with a fixed `role`, for the shorthands.
 *
 * @param {(typeof ROLES)[number]} role
 * @returns {typeof text}
 */
const with_role =
    (role) =>
    (t, opts = {}) =>
        text(t, { ...opts, role });

/** `w.title(text, options)`: `w.text` with `role: 'title'`. */
export const title = with_role('title');
/** `w.caption(text, options)`: `w.text` with `role: 'caption'`. */
export const caption = with_role('caption');
/** `w.detail(text, options)`: `w.text` with `role: 'detail'`. */
export const detail = with_role('detail');
/** `w.note(text, options)`: `w.text` with `role: 'note'`. */
export const note = with_role('note');
/** `w.display(text, options)`: `w.text` with `role: 'display'`. */
export const display = with_role('display');
