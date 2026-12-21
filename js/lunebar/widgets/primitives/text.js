// `w.text` and its shorthands (widgets.md, "Primitives"): a label with a role the text primitives
// style (`display`, `title`, `body`, `detail`, `caption`, `note`), added as the class
// `role-<role>` like the other closed-set props. The shorthands (`w.title`, `w.caption`, ...) fix
// the role, so they take no `role` option and report errors under their own name.
import { one_of } from '../../validate/checks.js';
import { define } from '../runtime/blueprint.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { fixed } from '../runtime/props.js';
import { build_label, TEXT_PROPS } from './label.js';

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
        const { role } = bp.props;
        return build_label(bp, mount, typeof role === 'string' ? [`role-${role}`] : []);
    },
});

/**
 * A shorthand: `w.text` with `role` fixed, defined under the role's own name.
 *
 * @param {(typeof ROLES)[number]} role
 */
const with_role = (role) =>
    define({
        type: role,
        content: ['text'],
        props: { ...COMMON_PROPS, ...TEXT_PROPS },
        build: (bp, mount) => build_label(bp, mount, [`role-${role}`]),
    });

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
