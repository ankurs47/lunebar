# Widget primitives

Built-in and custom widgets are made from the same primitives. Each is one GTK widget, so CSS
selectors follow GTK's node names (`scale trough highlight`, `levelbar block`).

## Decisions

- One form: `w.x(content, options)` ([api.md](api.md#widget-syntax)).
- **Behaviour widgets** (`w.counter`, `w.meter`, `w.toggle`, `w.cycle`, `w.menu`, `w.actions`)
  package the shapes most widgets share (#175).
- Every prop except `name`, `id`, `dropdown`, `status` and `on_*` may be a signal or function.
- **`status:` shows async state the same way everywhere:** a class, a tooltip line and, on a
  dropdown's content, a line above it (#211).
- State is expressed as classes; looks are CSS.
- Inputs are controlled: sliders and switches show their signal, not their own state, and set it
  when it's writable (#213).
- A signal child whose value is `null`, `false` or `''` hides, as a static `null` is skipped (#213).
- Structure primitives (`w.each`, `w.show`, `w.match`) insert children, not widgets.
- **Common layouts are parts** (`w.header`, `w.section`, `w.facts`, ...), styled by `base.css`, so
  a user's dropdown matches the built-ins (#214).
- **`w.define` makes a widget with options**, checked as a primitive's and taking the common props;
  the parts are written with it, and users share widgets with it (#214). Its `setup` makes what
  every mount of one call shares, such as a poll, so two bars don't fetch twice (#237).
- Animation is CSS plus `w.revealer`/`w.stack` transitions; no JS property animation.

## Common props

| Prop | Meaning |
| --- | --- |
| `name` | A class, the dropdown's class, and the name IPC uses to open its dropdown |
| `class`, `id` | Extra classes (`'a b'`, `{ critical: low, charging }`, or a list of those and string signals: `['card', q.trend, { problem }]`) and the CSS id |
| `tone` | `neutral`, `accent`, `info`, `success`, `warning`, `danger`, or `bar.tone(...)` (which is `null` between levels). The class `.tone-<value>` sets `--tone` and `--on-tone`, inherited, so the nearest wins |
| `emphasis` | `strong`, `normal`, `dim`, `muted`, `faint`: loudness, apart from hue |
| `variant` | `plain`, `tinted`, `filled`, `outline`: how the tone is applied |
| `size` | `sm`, `md`, `lg`: type, icons and padding scale together |
| `surface` | `none`, `panel`, `raised`, `sunken`, `overlay`: a container's background level |
| `visible` | Hide but keep built (compare `w.show`) |
| `tooltip` | Plain text, shown as it is: a window title or SSID needs no escaping |
| `tooltip_markup` | Pango markup instead of `tooltip`; giving both throws |
| `sensitive` | `false` greys out and ignores input |
| `hexpand`, `vexpand`, `halign`, `valign` | GTK packing; sizes and spacing are CSS |
| `span` | Columns taken in a `w.grid` |
| `min_width`, `min_height` | The widget's minimum size, in px (`width_request`): a dropdown's width, a cell's size |
| `on_click(self)`, `on_right_click(self)`, `on_middle_click(self)` | On any widget; a command array is spawned, its signals and functions read then (and closes the dropdown it's in) |
| `on_scroll(dir, self)` | `up`, `down`, `left`, `right`; touchpad accumulated into steps |
| `on_hover(inside, self)` | Pointer enters or leaves |
| `dropdown` | A content function, `w.dropdown(fn, options)`, or `false` ([dropdowns.md](dropdowns.md)) |
| `status` | A poll, async derive, source, `bar.follow` or `bar.action` whose state the widget shows ([below](#status)) |

`tone`, `emphasis`, `variant`, `size` and `surface` are closed sets: like every prop except the
fixed names they may be a signal or a function, and an unknown name is an error at the `w.*` call.
`null` is none, removing the class. Any tone also adds the class `toned`.

Handlers may wait (generators or `async`). Each gets the widget last, as `self`:
`self.dropdown.open()` and `.close()` act on its dropdown (`null` without one), as the tray opens a
menu-only item's menu on a left click.

## Primitives

| Primitive | GTK widget | Call |
| --- | --- | --- |
| `w.row`, `w.column` | `GtkBox.row`, `GtkBox.column` | `(children, { spacing, homogeneous })`; spacing from the theme unless given ([theming.md](theming.md#classes-and-the-node-tree)) |
| `w.group` | `GtkBox.group` | `(children, { spacing })`; hides while no child is visible |
| `w.grid` | `GtkGrid` | `(children, { columns, spacing })`, default 2 columns; `span` on children |
| `w.flow` | `GtkFlowBox` | `(children, { max_per_line, spacing })`; wrapping chips |
| `w.scroll` | `GtkScrolledWindow` | `(child, { max_height, max_width, horizontal })` |
| `w.overlay` | `GtkOverlay` | `([base, ...overlays])`; badges placed with `halign`/`valign` |
| `w.stack` | `GtkStack` | `(page, { name: widget }, { transition })`; every page kept |
| `w.revealer` | `GtkRevealer` | `(reveal, child, { transition, duration })` |
| `w.separator` | `GtkSeparator` | `({ orientation })` |
| `w.label` | `GtkLabel` | `(text, { markup, max_chars, min_chars, wrap, xalign })`; `min_chars` reserves room for n characters (`width_chars`), as a value's "100%" |
| `w.text` | `GtkLabel` | `(text, { role, markup, max_chars, wrap, xalign })`; `role` is `display`, `title`, `body`, `detail`, `caption` or `note`, added as the class `role-<role>` the text primitives style. Shorthands `w.title`, `w.caption`, `w.detail`, `w.note`, `w.display` fix the role and take no `role` |
| `w.icon` | `GtkImage` | `(icon)`: a `bar.icon` reference or theme name ([icons.md](icons.md)) |
| `w.image` | `GtkPicture` | `(src, { fit })`: path, `file://` or `https://` (cached); clips to `border-radius` |
| `w.progress` | `GtkLevelBar` | `(value, { min, max, marks, orientation })`; `marks: { warning: 70 }` become block classes |
| `w.spinner` | `GtkSpinner` | `(spinning)` |
| `w.graph` | Own, `GskPath` | `(values, { kind, min, max, reference, smooth })`; `line`, `area`, `bars` |
| `w.button` | `GtkButton` | `(content, { on_click })` |
| `w.slider` | `GtkScale` | `(value, { min, max, step, orientation, live })`; sets a writable `value`, or `on_change(v)` |
| `w.switch` | `GtkSwitch` | `(active)`; sets a writable `active`, or `on_toggle(active)`; `--switch-*` (track and thumb) |
| `w.entry` | `GtkEntry` | `(text, { placeholder, password, on_submit })`; typing sets a writable `text`, or `on_change(text)`; Enter calls `on_submit(text)`. Gets keys in a dropdown where `bar.caps.entry_keys` holds ([dropdowns.md](dropdowns.md), "Keyboard"); `--entry-bg`, `-border`, `-radius`, `-padding`, `--focus-ring` |
| `w.each` | none | `(items, row, { key })`; key `'id'`, a field name or `(item, index) => key` |
| `w.show` | none | `(when, child, fallback)` |
| `w.match` | none | `(value, { [v]: child }, fallback)` |

Later: `w.canvas` (shapes the primitives can't draw: a split bar, a range with a
dot, a pace tick, a span on a shared scale), `w.select`, widget tooltips, virtualized lists.

Children also take `bar.icon` references, which become `w.icon` the way strings become labels.

## Behaviour widgets

The shapes most bar widgets share, built from primitives in JS like the built-ins and taking the
common props. Built-ins use them too (volume's parts, battery and peripherals are meters, power
profile a cycle). `levels` are unconditional: a built-in whose levels hold only sometimes reads
`bar.tone` of a value that is `null` otherwise, and passes it as the meter's `tone`.

| Widget | Call | Behaviour |
| --- | --- | --- |
| `w.counter` | `(icon, count, { hide_zero })` | Icon and count; the count hides at 0, `.unread` while above; `hide_zero` hides the whole widget |
| `w.meter` | `(icon, value, { label, levels, below, max, step, format, graph, progress, value_chars })` | Icon and value (`format` `'percent'` of `max` by default, or `'bytes'`, `'duration'`, `'celsius'`, a function, or `false` for no text); `levels` (`{ warning: 70, critical: 90 }`, percent of `max`) become exclusive classes, `below: true` when low is bad; `graph: n` adds a history graph, `progress: true` a level bar; `step` scrolls a writable `value` within `0..max`, snapping to multiples of the step (47 → 50); `max` may change (a signal or function: a volume's highest level); `value_chars` reserves the value's room; its `tone` reaches the icon; default tooltip |
| `w.toggle` | `(active, { icons, label, on_toggle })` | `icons: [off, on]`, the one `selected` state while on. A click calls `on_toggle(!active)`, default setting a writable `active`; once its Promise settles, a poll's `refresh()` runs |
| `w.cycle` | `(value, choices, { names, icons, tones, label, label_chars, on_change })` | Icon and name of `value`, which is also a class; a click picks the next choice (round), scrolling steps and stops at the ends; hidden while `null`. `icons` and `tones` are objects by choice or functions; the current choice's tone tints the icon, `label_chars` keeps the name's width. `on_change` defaults to setting a writable `value`. `w.power_profile` is one |
| `w.actions` | `(items)` | A column of `{ label, icon, detail, tooltip, run }` buttons; `items` may be a signal. A click runs `run` (a command or function) and closes the dropdown |
| `w.menu` | `(icon, items, options)` | A button whose dropdown is `w.actions(items)` |

`w.toggle` is a bar button; `w.switch` stays GTK's switch for dropdown rows. A built-in rendered
as a behaviour widget is one widget with both classes (`.cycle.power_profile`); the props a user
gives still replace the built-in's own, but for `class`, which adds to its state classes.

## Parts

Layouts the built-ins' dropdowns share, exported from `w` and written with `w.define`, so each
takes the common props too and carries its type as a class. Every content argument and option is
reactive (a value, a signal or a function) except children, handlers and the writable signals an
input sets. A text argument hides its label while it is pending, `null`, `false` or `''`, as a
signal child does. `base.css` styles them with palette tokens; the classes are the styling
contract.

| Part | Tree | Classes and behaviour |
| --- | --- | --- |
| `w.header(title, { subtitle, icon, pill, trailing })` | row: icon in a tinted box, column(title, subtitle), pill (a chip) ?, trailing? | `.header`; `.title`, `.subtitle`; the icon reads `--header-icon-*`; a signal `pill` is a chip with its value as a class, a widget is its own pill (a chip with its tone) |
| `w.banner(text, { tone })` | label on the status line | `.banner`, `.status_line`; a tone tints it, as a raised notice; hidden while the text is. `status:` writes its own lines with `.status_line` ([Status](#status)) |
| `w.chip(text, { icon, on_click })` | button (with `on_click`) or box: icon?, text | `.chip`, a pill of `--chip-*`; a tone and variant tint it as other controls; a signal `text` hides it while empty |
| `w.empty(icon, title, { note, loading })` | column: icon (a spinner while `loading`), title, note? | `.empty`; what a list shows while there's nothing in it; `--empty-*` |
| `w.section(title, children)` | column: caption, ...children | `.section`, `.caption`; hides while every child is hidden, as `w.group` |
| `w.facts(entries, { key, spacing })` | grid of `[key, value]` pairs, 2 columns | `.facts`, `.key`, `.value`; the two-column case of `w.table`; leave a missing value out of the list instead (below) |
| `w.table(rows, { columns, keys, key, spacing })` | grid; each row a list of cells | `.table`; text cells in the first column are `.key` when `keys`; `--table-col-gap`, `--table-row-gap` |
| `w.stat(caption, value, { detail, note, progress, max, marks, chart, chart_kind, compact })` | column: line(caption, figure), detail?, note?, `w.progress`?, `w.graph`?; `compact` stacks the figure over its caption as a tile | `.stat`, `.caption`, `.figure`, `.detail`, `.note`; the level bar and chart only when given; `--stat-gap`, the panel variables on `.compact` |
| `w.gauge(value, { caption, low, high, min, max, marks, format })` | caption over the bar and its value, or a range's bounds on each side | `.gauge`, `.caption`, `.value`, `.low`, `.high`; `format` (default `percent`) reads the value's text, `false` leaves it out. The bounds and a caption are alternatives, not both |
| `w.ranked(name, figure, { max, format })` | row: name, figure, bar of its share | `.ranked`, `.name`, `.figure`; `max` is 100 by default (figures as percentages), a ranking passes its first row's figure; `format` `percent` of `max` |
| `w.message({ icon, title, body, time, source, actions, dismiss, dismissable, on_click, sensitive })` | card: row(button(icon?, column(row(title, time), body?, source?)), dismiss?), actions row | `.message` on the panel's surface; its tone (the urgency) draws the bar at its start; `actions` a list of `{ key, label, run, tooltip }`, `sensitive` gates them; the main area runs `on_click` (the default action), `dismiss` the close button, shown while `dismissable` |
| `w.item({ icon, mark, checked, title, subtitle, trailing, selected, busy, error, expanded, body, on_click, sensitive })` | column: button(row: icon?, column(title, subtitle), spinner while busy, trailing?), error line? | `.item`, `.busy` while busy, `.error` on the line; its `tone` reaches the lead and the title. Title and subtitle are cut with "…" past 40 characters. Insensitive while busy unless `sensitive` is given; `error` takes an error (its `reason`) or text: `busy: join.running, error: join.error` |
| `w.level(value, { icon, name, subtitle, muted, max, step })` | row: mute button(icon), column(row(name, subtitle), `w.slider`), percent | `.level`, `.muted`; the slider sets the writable `value` (a percent, shown as it is), `max` (100) bounds it; the button toggles a writable `muted`; the button reads the control variables, the slider the track variables |
| `w.choices(value, options, { names, icons })` | homogeneous row of buttons | `.choices`; `.choice` per button with the option as a class, `.selected` on the current (the one current-item state); a click sets the writable `value`. `names`, `icons`: objects or functions of the option; `--choice-padding`, `--choice-radius` |
| `w.list(items, row, { key, empty, empty_icon, status, spacing })` | status line?, `w.empty`?, `w.each(items, row, { key })` | `.list`; the placeholder (its icon, `empty_icon`, its title, `empty`) shows once there are no items and `status` (if given) has a value; the status line as on a dropdown's content ([Status](#status)) |
| `w.strip(items, row, { key })` | `w.each` in a row, on the bar | `.strip`; the bar's row of selectable buttons (workspaces, the taskbar, the tray): the buttons take the one `selected` state and `urgent`; a theme styles the strip with the module and group variables |
| `w.module(children)` | a row on the module surface | `.module`; the bar's unit: an icon and text, optionally a small graph or bar. Every bar child is one already (the bar classes its children); `w.module` is the explicit form for a user's own bar widget; `--module-*` |

## Defining widgets

`w.define(type, { content, options, fixed, setup, render })` returns the `w.<type>(content..., options)`
function, with the same checks and common-prop handling as the parts and built-ins:

```js
const temp = w.define('temp', {
    content: [bar.check.string],
    options: { warn: bar.check.number, unit: bar.check.one_of('c', 'f') },
    render([sensor], { warn = 80, unit = 'c' }, { output }) {
        const t = bar.poll(5, () => read(sensor));
        return w.label(() => `${t.get()}°`, { class: { hot: () => t.get() > warn } });
    },
});
temp('k10temp', { warn: 90, class: 'cpu' })
```

- `content` checks the arguments before the options, in order; `options` the widget's own. A
  check is `(value) => null | 'what was expected'`; `bar.check` has `any`, `number`, `boolean`,
  `string`, `callback`, `command`, `icon`, `signal`, `one_of(...)`, `list_of(check)`,
  `record_of(check)` and `optional(check)`, and a user's own is a plain function.
- **Checks type the widget** for editors and `tsc` (#95): `w.<type>`'s arguments are typed from
  its content and option checks, a reactive one also taking a signal or a function, so a primitive,
  a built-in and a config's own widget are typed alike. `bar.check`'s checks carry their types; a
  user's own is `unknown` unless typed: `/** @type {import('lunebar').Check<number>} */`.
- Content and options are reactive unless `fixed` names them (options by name, content by index):
  callbacks, children and the writable signals an input sets. A reactive one's signal or function
  passes at the call, and each value it produces is checked, a bad one logged at the call.
- At the call, a bad value or unknown option (with a suggestion) throws at the caller's line,
  prefixed `w.<type>:`.
- `setup(content, options)`, if given, runs once per call, after the checks and under the
  caller's owner (the config's, at the top level), with the content and the widget's own options
  as given. What it returns is shared by every mount of that call, and freed with the caller's
  owner: one poll for every bar, where `render` would make one per bar.
- `render(content, options, { output, bar }, shared)` runs once per mount under its owner, so
  state it makes is per mount and freed with it; `shared` is what `setup` returned. It returns one child, the root, or `null` to build nothing
  at all (a capability the widget needs is missing: `if (!bar.caps.windows) return null`).
- The common props given replace the root's own, except `class`, which adds; the root gets `type`
  as a class, and `name` defaults to `type`. An option named like a common prop (`w.item`'s
  `on_click`) is the widget's own. A root that takes no common props (text, `w.show`, a component)
  is put in a column that hides while what it built is hidden or nothing, so
  `w.show(svc.x.available, ...)` takes no room while unavailable.

## Status

`status: s` takes a poll, an async derive, a source, `bar.follow` or an action; anything else is
an error at the `w.*` call. The widget has one of these classes at a time, or none:

| Class | When |
| --- | --- |
| `.pending` | No value yet and no error; an action: running |
| `.failed` | No value and the last run failed; an action: its last run failed |
| `.stale` | A value, and the last run failed |

While `.failed` or `.stale`, a line follows the tooltip prop's text (or is the tooltip; escaped
after a `tooltip_markup`):
`Update failed 5 min ago: <reason>`, re-rendered each minute; an action's is `Failed: <reason>`.
The reason is the error's `reason`, else its message. A plain source and `bar.follow` have no
error, so they are only ever `.pending`.

On a dropdown's content (the `w.column` or `w.row` the content is), `status` also puts a label
with `.status_line` first: "Loading…" with `.pending`, or "Update failed: <reason>" with `.failed`
or `.stale`; hidden otherwise. Other content gets the classes and the tooltip only.

```js
const weather = bar.poll('10m', () => bar.http.json(url));
w.label(() => `${weather.get().temp}°`, { status: weather, dropdown: () => w.column(rows, { status: weather }) })
```

## Notes

- **`visible` hides; `w.show` stops.** `visible` keeps the widget built, its props subscribed and
  its polls running. `w.show` and `w.match` build a branch only when chosen and dispose it after
  ([api.md](api.md#patterns)). A branch is a child, or a function given the
  value's fields when it makes state of its own.
- **`w.each`** keeps rows whose key is unchanged; `row` is called once per key. Items are keyed by
  `id`; a plain object without one, and a number, by its index, so a reused row updates in place
  (per-core loads `[12, 40, 12]` are no clash); a string by its value. A key function gets
  `(item, index)`. A plain item's fields arrive as signals (updated when the item under that key
  changes), then the item's signal; an array's elements arrive the same way, as a list of signals
  (`([caption, value]) => ...`); a number arrives as a signal; a service's live item and a string
  as they are. A row may return an array, which in a `w.grid` is that many cells in order, nested
  `w.each` ranges included (a week's number, then its days); an empty cell is `w.label('')`. Facts
  in a grid come from a derive that leaves out missing ones, keyed by caption, since a removed
  cell moves every cell after it:
  `w.grid(w.each(facts, ([c, v]) => [c, v], { key: ([c]) => c }), { columns: 2 })`. A key covers whatever decides a row's shape (a menu entry that can become a
  separator keys on its kind too). Duplicate keys are an error (first kept). Structure primitives
  work in any container and nest.
- **Option errors** throw at the `w.*` call with a suggestion; a reactive value is checked per
  value and a bad one is logged and not applied. Component functions must return widgets, not
  Promises.
- **Controlled inputs.** `w.slider` and `w.switch` set a writable value (a state, a service's
  writable field, a `fields()` field), as `w.toggle` and `w.cycle` do; `on_change`/`on_toggle`
  replaces that, and with neither and a read-only value the call throws. While the pointer holds a
  slider, incoming values are ignored; let go after a move, it stays there until the signal next
  changes (a monitor over DDC/CI answers in a second or two), or shows the signal again after
  6 s with no answer, so a refused move goes back. Its sets are
  throttled to 50 ms; `live: false` sets once on release instead (a media seek), and a scroll or
  key at once. A `null` value shows the slider at its lower end. An `on_toggle` returning a
  Promise is awaited, then the switch shows its signal, so a failed flip goes back.
- **Images:** raw pixels from D-Bus are written to PNG files by the service, so `src` stays a
  plain value. Icons are `w.icon`, never `w.image`.
- **`w.graph`** draws the array it's given (`bar.history` keeps samples). `min`/`max` default to the
  data's range; set them to share a scale in a `w.overlay`. Colour is CSS `color`; default size
  40×16 px. `smooth` never overshoots. One series in v1.
- **`w.progress`** uses `GtkLevelBar` for named threshold offsets; the base stylesheet colours
  `.warning` and `.critical` blocks.
