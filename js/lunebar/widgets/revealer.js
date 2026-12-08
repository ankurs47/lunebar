// `w.revealer`: one child that slides or fades in and out, as a GtkRevealer (widgets.md). Unlike
// `w.show`, the child stays built while hidden: for expand-in-place detail panes.

import { boolean, duration, one_of } from '../checks.js';
import { seconds } from '../time.js';
import { bind_prop, bind_props } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { set_child } from './mount.js';
import { value } from './props.js';
import { Widget } from './widget.js';

const TRANSITIONS = ['none', 'crossfade', 'slide_down', 'slide_up', 'slide_left', 'slide_right'];

/** `w.revealer(reveal, child, { transition, duration })`; slides down over GTK's 250 ms by default. */
export const revealer = define({
    type: 'revealer',
    content: ['reveal', 'children'],
    props: {
        ...COMMON_PROPS,
        reveal: value(boolean),
        transition: value(one_of(...TRANSITIONS)),
        duration: value(duration),
    },
    build(bp, mount) {
        const widget = new Widget('revealer');
        bind_props(widget, bp, mount, { transition: 'transition_type' });
        bind_prop(bp, 'duration', mount, (v) =>
            widget.set('transition_duration', Math.round(seconds(v) * 1000)),
        );
        set_child(widget, bp, mount);
        bind_props(widget, bp, mount, { reveal: 'reveal_child' });
        apply_common(widget, bp, mount);
        return widget;
    },
});
