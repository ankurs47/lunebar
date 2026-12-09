// The widget primitives and the built-in widgets as `w` (widgets.md, builtins.md).

import { battery } from '../builtins/battery.js';
import { clock } from '../builtins/clock.js';
import { focused_window } from '../builtins/focused_window.js';
import { network } from '../builtins/network.js';
import { peripherals } from '../builtins/peripherals.js';
import { power_profile } from '../builtins/power_profile.js';
import { taskbar } from '../builtins/taskbar.js';
import { tray } from '../builtins/tray.js';
import { urgent } from '../builtins/urgent.js';
import { volume } from '../builtins/volume.js';
import { workspaces } from '../builtins/workspaces.js';
import { actions, menu } from './actions.js';
import { column, row } from './box.js';
import { match, show } from './branch.js';
import { button } from './button.js';
import { calendar } from './calendar.js';
import { counter } from './counter.js';
import { cycle } from './cycle.js';
import { define_widget } from './define.js';
import { dropdown } from './dropdown.js';
import { each } from './each.js';
import { flow } from './flow.js';
import { graph } from './graph.js';
import { grid } from './grid.js';
import { group } from './group.js';
import { icon } from './icon.js';
import { image } from './image.js';
import { label } from './label.js';
import { meter } from './meter.js';
import { overlay } from './overlay.js';
import { choices } from './parts/choices.js';
import { fact } from './parts/fact.js';
import { header } from './parts/header.js';
import { item } from './parts/item.js';
import { level } from './parts/level.js';
import { list } from './parts/list.js';
import { section } from './parts/section.js';
import { stat } from './parts/stat.js';
import { progress } from './progress.js';
import { revealer } from './revealer.js';
import { scroll } from './scroll.js';
import { separator } from './separator.js';
import { slider } from './slider.js';
import { spinner } from './spinner.js';
import { stack } from './stack.js';
import { toggle_switch } from './switch.js';
import { toggle } from './toggle.js';

/** The widget primitives and built-ins: `w.row`, `w.label`, `w.clock`, ... (widgets.md). */
export const w = Object.freeze({
    clock,
    workspaces,
    focused_window,
    taskbar,
    tray,
    urgent,
    volume,
    network,
    battery,
    peripherals,
    power_profile,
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
    icon,
    image,
    progress,
    spinner,
    graph,
    calendar,
    button,
    slider,
    switch: toggle_switch,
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
    header,
    section,
    fact,
    stat,
    item,
    level,
    choices,
    list,
    define: define_widget,
});
