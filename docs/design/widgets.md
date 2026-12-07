# Widget primitives

Built-in and custom widgets are made from the same primitives. Each one is a single GTK widget, so
CSS selectors follow GTK's node names (`scale trough highlight`, `levelbar block`). The list comes
from what the reference Quickshell bar actually uses: labels, rows and columns, list repeaters,
sparklines, meters, grids, wrapping chip rows, scroll lists, expand-in-place detail panes and app
icons.

**Common props**, accepted by every primitive. Every prop, here and in the table below, except
`name`, `id`, `dropdown` and the `on_*` handlers may be a signal or a function that re-runs when
the signals it reads change.

| Prop | Meaning |
| --- | --- |
| `name` | Type class (`.github`), the dropdown's class, and the name IPC and `bar.dropdown.open` use to open its dropdown |
| `class`, `id` | Extra CSS classes and the CSS id. State is expressed as classes: a string (`'a b'`), static or reactive, or an object of conditions by class (`class: { critical: low, charging }`), each a value, signal or function |
| `visible` | Hides the widget but keeps it built (compare `w.show`) |
| `tooltip` | Text or Pango markup |
| `sensitive` | `false` greys it out and ignores input |
| `hexpand`, `vexpand`, `halign`, `valign` | GTK packing: `"start"`, `"center"`, `"end"`, `"fill"`. Sizes, margins and padding are CSS |
| `span` | The number of columns it takes in a `w.grid` (default 1); ignored elsewhere |
| `on_click`, `on_right_click`, `on_middle_click` | Click handlers, on any widget (a `GtkGestureClick`), not only buttons |
| `on_scroll(dir)` | `"up"`, `"down"`, `"left"`, `"right"`; touchpad scrolling is accumulated into steps |
| `on_hover(inside)` | Pointer enters or leaves |
| `dropdown` | A function that builds the content of a popover anchored here, run on each open; `w.dropdown(content, options)` for options; `false` removes a built-in widget's dropdown. See [dropdowns.md](dropdowns.md) |

Handlers may wait, as generators or `async` functions, like every callback
([api.md](api.md#reactivity)). Every primitive has one form, `w.x(content, options)`: the content
first, options (common props and its own) in an object last. `w.*` returns a blueprint that is
built on each mount, and children may be strings, signals and component functions; see
[Widget syntax](api.md#widget-syntax).

| Primitive | GTK widget | Call: content, then options | Events | When |
| --- | --- | --- | --- | --- |
| `w.row`, `w.column` | `GtkBox`. Container: children in a single line, horizontal (row) or vertical (column) | `w.row(children, { spacing, homogeneous })` | | v1 |
| `w.group` | `GtkBox` with the `group` class. Container: a row CSS can draw as one pill; hides itself while none of its children is visible ([config.md](config.md#sections-and-groups)) | `w.group(children, { spacing })` | | v1 |
| `w.grid` | `GtkGrid`. Container: children in rows and columns | `w.grid(children, { columns })`; children fill cells left to right, wrapping after `columns` (default 2); `span` on a child | | v1 |
| `w.flow` | `GtkFlowBox` (no selection). Container: children wrap onto new lines, like chips | `w.flow(children, { max_per_line, spacing })` | | v1 |
| `w.scroll` | `GtkScrolledWindow`. Container (one child): scrollbars once the child exceeds a size | `w.scroll(child, { max_height, max_width, horizontal })`: the child's size until the limit; scrolls vertically unless `horizontal` | | v1 |
| `w.overlay` | `GtkOverlay`. Container: children stacked on top of a base child, e.g. a badge on an icon | `w.overlay([base, ...overlays])`, overlays placed with `halign`/`valign` (badges) | | v1 |
| `w.stack` | `GtkStack`. Container: named pages, one shown at a time, with a transition | `w.stack(page, { name: widget }, { transition })`; `page` is a signal of a name; every page is built and kept, and the stack takes the shown page's size | | v1 |
| `w.revealer` | `GtkRevealer`. Container (one child): slides or fades the child in and out | `w.revealer(reveal, child, { transition, duration })`; `duration` in seconds, like every duration | | v1 |
| `w.separator` | `GtkSeparator`. Leaf: a thin line between items | `w.separator({ orientation })`: horizontal by default, as GTK's; `'vertical'` between the items of a row | | v1 |
| `w.label` | `GtkLabel`. Leaf: text | `w.label(text, { markup, max_chars, wrap, xalign })`; `markup: true` reads the text as Pango markup, `max_chars` ellipsizes | | v1 |
| `w.icon` | `GtkImage` (a glyph draws in it as a symbolic paintable). Leaf: an icon | `w.icon(icon)`: a `bar.icon` reference (including `bar.icon.app(app_id)` and `bar.icon.glyph(codepoint, fallback)`), or a theme icon name (symbolic aware). Resolution in [icons.md](icons.md) | | v1 |
| `w.image` | `GtkPicture`. Leaf: a picture scaled to fit, e.g. album art | `w.image(src, { fit })`: a path, `file://`, `https://` (fetched async, cached); `fit` is `contain` or `cover`. Clips the picture to its CSS `border-radius`, since GTK CSS has no `overflow` | | v1 |
| `w.progress` | `GtkLevelBar`. Leaf: a bar filled to a level | `w.progress(value, { min, max, marks, orientation })`, 0 to 100 by default; `marks: { warning: 70, critical: 90 }` name the bands above each threshold, which become `block.filled.warning` etc. in CSS (`.normal` below the lowest) | | v1 |
| `w.spinner` | `GtkSpinner`. Leaf: a busy indicator | `w.spinner(spinning)`, spinning unless `false` | | v1 |
| `w.graph` | Own widget, drawn with `GskPath`. Leaf: a sparkline, area or bar chart | `w.graph(values, { kind, min, max, reference, smooth })`; `kind` is `line`, `area` or `bars` | | v1 |
| `w.calendar` | `GtkCalendar`. Leaf: a month grid with day selection | `w.calendar(date, { week_numbers, marked })`: dates as `'YYYY-MM-DD'` (or a `Date` going in); `marked` days show in whichever month is shown | `on_select(date)`, user picks only | v1 |
| `w.button` | `GtkButton`. Container: a clickable area around its content | `w.button(content, { on_click })`: a child, or several side by side (`[w.icon(i), 'Go']`) | `on_click` (also keyboard activation) | v1 |
| `w.slider` | `GtkScale`. Leaf: a draggable value, e.g. volume | `w.slider(value, { min, max, step, orientation })`, 0 to 100 in steps of 1 by default | `on_change(v)`, snapped to `step` | v1 |
| `w.switch` | `GtkSwitch`. Leaf: an on/off toggle | `w.switch(active)` | `on_toggle(active)` | v1 |
| `w.each` | None. Structure: one child in its parent per list item | `w.each(items, row, { key })`: `items` (signal of a list), `row(fields, item)`, `key` (field or function, default `'id'`) | | v1 |
| `w.show` | None. Structure: a child in its parent while a condition holds | `w.show(when, child, fallback)`: each branch a child, or a function given the value's fields | | v1 |
| `w.match` | None. Structure: a child in its parent, chosen by a value | `w.match(value, { [v]: widget }, fallback)`: each branch a child, or a function | | v1 |
| `w.entry` | `GtkEntry`. Leaf: a one-line text field | `w.entry(text, { placeholder, password })` | `on_change`, `on_submit` | Later (#70) |
| `w.canvas` | `GtkDrawingArea`. Leaf: free drawing from JS | `w.canvas(draw)`, `draw(ctx, w, h)` with a small drawing API | | Later |
| `w.select` | `GtkDropDown`. Leaf: pick one item from a list | `w.select(items, selected)` | `on_select` | Later |
| Rich tooltips | `GtkTooltip` with a widget. Container: a tooltip that holds any widget | `tooltip: <widget>` | | Later |
| Virtualized lists | `GtkListView`. Container: builds only the rows on screen | for thousands of rows | | Later, if `w.each` in `w.scroll` is too slow |

Notes:

- **`visible`, `w.show`, `w.revealer`.** `visible` keeps the widget built and hidden. `w.show` and
  `w.match` build a branch only when it's chosen and dispose of it (and its signal subscriptions)
  when it isn't. A branch is a child (`fallback: 'Nothing playing'`), which costs nothing until
  built since blueprints are only descriptions, or a function returning one when the branch makes
  state of its own. `w.revealer` keeps its child
  built and animates it in and out, which is what expand-in-place detail panes need.
- **Structure primitives aren't widgets.** `w.each`, `w.show` and `w.match` insert children into the
  container they sit in. Used where a single widget is expected (a dropdown function returning `w.each(...)`), they
  are wrapped in a `w.column`. `w.each` keeps the rows whose key is unchanged and only builds or
  drops the others; `row` is called once per key. So that a kept row still sees new data (a
  notification's body replaced), `row` receives a plain item's fields as signals, which `w.each`
  updates whenever the item under that key changes, and the item's signal second:
  `w.each(notifs, n => w.label(n.title))`. A service's live item (a network, a sink) is passed as
  it is, since its fields are already signals: `w.each(networks, net => w.label(net.ssid))`
  ([api.md](api.md#services-in-js)). `w.show`'s branch function gets its value's fields the same
  way: `w.show(svc.media.player, p => w.label(p.title), 'Nothing playing')`. A string
  or number item is passed as it is too, and is its own key. Items with the same key are an error;
  the first is kept. Rows are placed in the parent by a range that remembers its place among the
  siblings (GTK has no placeholder nodes), so `w.each`, `w.show` and `w.match` work in any
  container and nested in each other.
- **Errors in options.** Making a blueprint checks its options: an unknown option or a static value
  of the wrong type throws at the `w.*` call, with a suggestion for a misspelling. A signal or
  function is checked on each value it produces; a bad one is logged at the `w.*` call and not
  applied, so the widget keeps its last value. Component and branch functions must return
  widgets at once: a Promise is an error.
- **`w.list` is dropped.** With click-only dropdowns a list is `w.each` in a `w.column`, inside a
  `w.scroll` when it's long. `GtkListBox` would add selection and keyboard navigation that the bar
  can't use without keyboard focus.
- **Inputs are controlled.** `w.slider` and `w.switch` show their `value`/`active` signal; user input
  calls the handler, and the widget follows the signal when the service confirms. While the pointer
  holds the slider, incoming values are ignored so it doesn't jump; letting go shows the signal
  again (what changed meanwhile, or the drag undone if the service refused it). `on_change` is
  throttled to once per 50 ms, the latest value last. A flipped switch that the signal hasn't
  confirmed yet is drawn by GTK as pending (`active` and `state` differ). An `on_toggle` that
  returns a Promise (a VPN connecting) is waited on, then the switch shows its signal again, so a
  flip that failed goes back instead of staying half on.
- **Images.** One `src` prop dispatches on the scheme: MPRIS art URLs are either `file://` or
  `https://`. Raw pixel data from D-Bus is written out as a PNG file by the service, so it stays a
  plain value: tray pixmaps are (services.md, `svc.tray`), and notification `image-data` would be
  too. Icons are `w.icon`, never `w.image`.
- **`w.graph`.** It draws the array it's given; keeping history is the config's job, with a helper
  `bar.history(signal, n)` that returns a signal of the last `n` samples. `min`/`max` default to the
  data's range (bars stand on zero unless `min` is set); set them so overlaid graphs (in
  `w.overlay`) share a scale. `reference` draws a dashed line (a stock's previous close). Colours
  come from CSS (`color` for the line, with the fill derived from it; `graph > .reference` for the
  dashed line); its size is CSS too, 40×16 px in the base stylesheet. `smooth` curves through the
  midpoints between samples, so it never overshoots the data. One series per graph in v1;
  multi-series later.
- **`w.progress` uses `GtkLevelBar`**, not `GtkProgressBar`, because its named offsets give the
  warning/critical thresholds the reference meters use, styled per block in CSS. The base
  stylesheet colours `.warning` and `.critical` blocks; other mark names are the theme's to style.
- **Animation** is CSS (transitions and `@keyframes`, both supported by GTK CSS) plus `w.revealer`
  and `w.stack` transitions. A badge bounce is a class toggled for a moment. Property animation from
  JS is not planned.
- **`w.calendar`** is GTK's, styled with CSS; a fully custom calendar can be built from `w.grid` and
  `w.each`.
