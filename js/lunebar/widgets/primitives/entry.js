// `w.entry`: a line of text input, as a GtkEntry (widgets.md, "Inputs are controlled"). It shows its
// `text` signal; typing sets a writable `text`, or calls `on_change`, and Enter calls `on_submit`.
// It takes keys in a dropdown where `bar.caps.entry_keys` holds (dropdowns.md, "Keyboard").

import { is_writable } from '../../reactive/signal.js';
import { boolean, callback, string, text } from '../../validate/checks.js';
import { bind_prop, bind_props } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { apply_common, handler_of, input_of } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { fixed, value } from '../runtime/props.js';

/** `w.entry(text, { placeholder, password, on_change, on_submit })`. */
export const entry = define({
    type: 'entry',
    content: ['text'],
    props: {
        ...COMMON_PROPS,
        text: value(text),
        placeholder: value(string),
        password: fixed(boolean),
        on_change: fixed(callback),
        on_submit: fixed(callback),
    },
    check: (props) =>
        'on_change' in props || 'on_submit' in props || is_writable(props.text)
            ? null
            : 'give on_change or on_submit, or a writable signal to set',
    build(bp, mount) {
        const widget = mount.widget('entry');
        if (bp.props.password === true) {
            widget.set('visibility', false);
            widget.set('input_purpose', 'password');
        }
        bind_props(widget, bp, mount, { placeholder: 'placeholder_text' });
        /** The text last shown from the signal, so setting it isn't taken for typing. */
        let shown = '';
        bind_prop(bp, 'text', mount, (v) => {
            shown = v == null ? '' : String(v);
            // Only a change: setting the text it has would move the cursor to the end.
            if (widget.get('text') !== shown) widget.set('text', shown);
        });
        const typed = typing(bp, mount);
        mount.on(widget, 'input', (/** @type {string} */ t) => {
            if (t !== shown) typed(t);
        });
        if ('on_submit' in bp.props) mount.on(widget, 'submit', handler_of(bp, 'on_submit', mount));
        return apply_common(widget, bp, mount);
    },
});

/**
 * What typing calls: `on_change`, or the writable `text`'s set; nothing when neither is given.
 *
 * @param {import('../runtime/blueprint.js').Blueprint} bp
 * @param {import('../runtime/mount.js').Mount} mount
 * @returns {(text: string) => void}
 */
function typing(bp, mount) {
    if ('on_change' in bp.props || is_writable(bp.props.text)) {
        return input_of(bp, 'text', 'on_change', mount);
    }
    return () => {};
}
