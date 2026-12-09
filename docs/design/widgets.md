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
- `w.list` is dropped: `w.each` in a `w.column` (in a `w.scroll` when long).
- Animation is CSS plus `w.revealer`/`w.stack` transitions; no JS property animation.

## Common props

| Prop | Meaning |
| --- | --- |
| `name` | A class, the dropdown's class, and the name IPC uses to open its dropdown |
| `class`, `id` | Extra classes (`'a b'`, `{ critical: low, charging }`, or a list of those and string signals: `['card', q.trend, { problem }]`) and the CSS id |
| `visible` | Hide but keep built (compare `w.show`) |
| `tooltip` | Plain text, shown as it is: a window title or SSID needs no escaping |
| `tooltip_markup` | Pango markup instead of `tooltip`; giving both throws |
| `sensitive` | `false` greys out and ignores input |
| `hexpand`, `vexpand`, `halign`, `valign` | GTK packing; sizes and spacing are CSS |
| `span` | Columns taken in a `w.grid` |
| `on_click(self)`, `on_right_click(self)`, `on_middle_click(self)` | On any widget; a command array is spawned, its signals and functions read then (and closes the dropdown it's in) |
| `on_scroll(dir, self)` | `up`, `down`, `left`, `right`; touchpad accumulated into steps |
| `on_hover(inside, self)` | Pointer enters or leaves |
| `dropdown` | A content function, `w.dropdown(fn, options)`, or `false` ([dropdowns.md](dropdowns.md)) |
| `status` | A poll, async derive, source, `bar.follow` or `bar.action` whose state the widget shows ([below](#status)) |

Handlers may wait (generators or `async`). Each gets the widget last, as `self`:
`self.dropdown.open()` and `.close()` act on its dropdown (`null` without one), as the tray opens a
menu-only item's menu on a left click.

## Primitives

| Primitive | GTK widget | Call |
| --- | --- | --- |
| `w.row`, `w.column` | `GtkBox` | `(children, { spacing, homogeneous })` |
| `w.group` | `GtkBox.group` | `(children, { spacing })`; hides while no child is visible |
| `w.grid` | `GtkGrid` | `(children, { columns })`, default 2 columns; `span` on children |
| `w.flow` | `GtkFlowBox` | `(children, { max_per_line, spacing })`; wrapping chips |
| `w.scroll` | `GtkScrolledWindow` | `(child, { max_height, max_width, horizontal })` |
| `w.overlay` | `GtkOverlay` | `([base, ...overlays])`; badges placed with `halign`/`valign` |
| `w.stack` | `GtkStack` | `(page, { name: widget }, { transition })`; every page kept |
| `w.revealer` | `GtkRevealer` | `(reveal, child, { transition, duration })` |
| `w.separator` | `GtkSeparator` | `({ orientation })` |
| `w.label` | `GtkLabel` | `(text, { markup, max_chars, wrap, xalign })` |
| `w.icon` | `GtkImage` | `(icon)`: a `bar.icon` reference or theme name ([icons.md](icons.md)) |
| `w.image` | `GtkPicture` | `(src, { fit })`: path, `file://` or `https://` (cached); clips to `border-radius` |
| `w.progress` | `GtkLevelBar` | `(value, { min, max, marks, orientation })`; `marks: { warning: 70 }` become block classes |
| `w.spinner` | `GtkSpinner` | `(spinning)` |
| `w.graph` | Own, `GskPath` | `(values, { kind, min, max, reference, smooth })`; `line`, `area`, `bars` |
| `w.calendar` | `GtkCalendar` | `(date, { week_numbers, marked })`; `on_select(date)` |
| `w.button` | `GtkButton` | `(content, { on_click })` |
| `w.slider` | `GtkScale` | `(value, { min, max, step, orientation, live })`; sets a writable `value`, or `on_change(v)` |
| `w.switch` | `GtkSwitch` | `(active)`; sets a writable `active`, or `on_toggle(active)` |
| `w.each` | none | `(items, row, { key })`; key `'id'`, a field name or `(item, index) => key` |
| `w.show` | none | `(when, child, fallback)` |
| `w.match` | none | `(value, { [v]: child }, fallback)` |

Later: `w.entry` (#70), `w.canvas`, `w.select`, widget tooltips, virtualized lists.

Children also take `bar.icon` references, which become `w.icon` the way strings become labels.

## Behaviour widgets

The shapes most bar widgets share, built from primitives in JS like the built-ins and taking the
common props. Built-ins use them too (volume's parts, battery and peripherals are meters, power
profile a cycle). `levels` are unconditional: a built-in whose levels hold only sometimes (battery,
low only on battery) passes its own classes from `bar.levels` of a value that is `null` otherwise.

| Widget | Call | Behaviour |
| --- | --- | --- |
| `w.counter` | `(icon, count, { hide_zero })` | Icon and count; the count hides at 0, `.unread` while above; `hide_zero` hides the whole widget |
| `w.meter` | `(icon, value, { label, levels, below, max, step, format, graph, progress })` | Icon and value (`format` `'percent'` of `max` by default, or `'bytes'`, `'duration'`, `'celsius'`, a function, or `false` for no text); `levels` (`{ warning: 70, critical: 90 }`, percent of `max`) become exclusive classes, `below: true` when low is bad; `graph: n` adds a history graph, `progress: true` a level bar; `step` scrolls a writable `value` within `0..max`, snapping to multiples of the step (47 → 50); default tooltip |
| `w.toggle` | `(active, { icons, label, on_toggle })` | `icons: [off, on]`, `.active`. A click calls `on_toggle(!active)`, default setting a writable `active`; once its Promise settles, a poll's `refresh()` runs |
| `w.cycle` | `(value, choices, { names, icons, label, on_change })` | Icon and name of `value`, which is also a class; a click picks the next choice (round), scrolling steps and stops at the ends; hidden while `null`. `icons` is an object or a function; `on_change` defaults to setting a writable `value`. `w.power_profile` is one |
| `w.actions` | `(items)` | A column of `{ label, icon, detail, tooltip, run }` buttons; `items` may be a signal. A click runs `run` (a command or function) and closes the dropdown |
| `w.menu` | `(icon, items, options)` | A button whose dropdown is `w.actions(items)` |

`w.toggle` is a bar button; `w.switch` stays GTK's switch for dropdown rows. A built-in rendered
as a behaviour widget is one widget with both classes (`.cycle.power_profile`); the props a user
gives still replace the built-in's own, but for `class`, which adds to its state classes.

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

- **`visible` vs `w.show`.** `visible` keeps the widget built. `w.show` and `w.match` build a
  branch only when chosen and dispose it after. A branch is a child, or a function given the
  value's fields when it makes state of its own.
- **`w.each`** keeps rows whose key is unchanged; `row` is called once per key. Items are keyed by
  `id`; a plain object without one, and a number, by its index, so a reused row updates in place
  (per-core loads `[12, 40, 12]` are no clash); a string by its value. A key function gets
  `(item, index)`. A plain item's fields arrive as signals (updated when the item under that key
  changes), then the item's signal; a number arrives as a signal; a service's live item and a
  string as they are. A key covers whatever decides a row's shape (a menu entry that can become a
  separator keys on its kind too). Duplicate keys are an error (first kept). Structure primitives
  work in any container and nest.
- **Option errors** throw at the `w.*` call with a suggestion; a reactive value is checked per
  value and a bad one is logged and not applied. Component functions must return widgets, not
  Promises.
- **Controlled inputs.** `w.slider` and `w.switch` set a writable value (a state, a service's
  writable field, a `fields()` field), as `w.toggle` and `w.cycle` do; `on_change`/`on_toggle`
  replaces that, and with neither and a read-only value the call throws. While the pointer holds a
  slider, incoming values are ignored; on release it shows the signal again. Its sets are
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
