// The widget primitives and the built-in widgets as `w` (widgets.md, builtins.md). The built-ins
// are written in the public API and call `w.define` as they load, so they join `w` last, through
// `add_builtins` (index.js).

import { actions, menu } from './actions.js';
import { column, row } from './box.js';
import { match, show } from './branch.js';
import { button } from './button.js';
import { counter } from './counter.js';
import { cycle } from './cycle.js';
import { define_widget } from './define.js';
import { dropdown } from './dropdown.js';
import { each } from './each.js';
import { entry } from './entry.js';
import { flow } from './flow.js';
import { graph } from './graph.js';
import { grid } from './grid.js';
import { group } from './group.js';
import { icon } from './icon.js';
import { icon_button } from './icon_button.js';
import { image } from './image.js';
import { label } from './label.js';
import { meter } from './meter.js';
import { overlay } from './overlay.js';
import { banner } from './parts/banner.js';
import { chip } from './parts/chip.js';
import { choices } from './parts/choices.js';
import { empty } from './parts/empty.js';
import { facts } from './parts/facts.js';
import { gauge } from './parts/gauge.js';
import { header } from './parts/header.js';
import { item } from './parts/item.js';
import { level } from './parts/level.js';
import { list } from './parts/list.js';
import { message } from './parts/message.js';
import { module_widget } from './parts/module.js';
import { panel } from './parts/panel.js';
import { ranked } from './parts/ranked.js';
import { section } from './parts/section.js';
import { stat } from './parts/stat.js';
import { strip } from './parts/strip.js';
import { table } from './parts/table.js';
import { progress } from './progress.js';
import { revealer } from './revealer.js';
import { scroll } from './scroll.js';
import { separator } from './separator.js';
import { slider } from './slider.js';
import { spinner } from './spinner.js';
import { stack } from './stack.js';
import { toggle_switch } from './switch.js';
import { caption, detail, display, note, text, title } from './text.js';
import { toggle } from './toggle.js';

const primitives = {
    row,
    column,
    group,
    grid,
    flow,
    scroll,
    overlay,
    stack,
    revealer,
    separator,
    label,
    text,
    title,
    caption,
    detail,
    note,
    display,
    icon,
    image,
    progress,
    spinner,
    graph,
    button,
    icon_button,
    slider,
    switch: toggle_switch,
    entry,
    each,
    show,
    match,
    dropdown,
    counter,
    meter,
    toggle,
    cycle,
    actions,
    menu,
    banner,
    chip,
    empty,
    gauge,
    ranked,
    facts,
    table,
    message,
    header,
    panel,
    section,
    stat,
    item,
    level,
    choices,
    list,
    strip,
    module: module_widget,
    /**
     * `w.define(type, spec)`: the `check` across content and options is Lunebar's own.
     *
     * @template {readonly import('../checks.js').Check<any>[]} [const C=[]]
     * @template {Record<string, import('../checks.js').Check<any>>} [O=Record<string, any>]
     * @template {readonly (string | number)[]} [const F=[]]
     * @param {string} type
     * @param {import('./define.js').Spec<C, O, F>} spec
     * @returns {import('./define.js').DefinedWidget<C, O, F>}
     */
    define: (type, spec) => define_widget(type, spec),
};

/** @typedef {typeof import('../builtins/all.js')} Builtins */

/** The widget primitives and built-ins: `w.row`, `w.label`, `w.clock`, ... (widgets.md). */
export const w = /** @type {Readonly<typeof primitives & Builtins>} the built-ins join it in
    `add_builtins`, before config code can import it */ (/** @type {unknown} */ (primitives));

/**
 * Adds the built-ins to `w`, and freezes it.
 *
 * @param {Builtins} builtins
 */
export function add_builtins(builtins) {
    Object.freeze(Object.assign(primitives, builtins));
}
