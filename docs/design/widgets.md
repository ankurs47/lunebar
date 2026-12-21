# Widget primitives

Built-in and custom widgets are made from the same primitives. Each is one GTK widget, so CSS
selectors follow GTK's node names (`scale trough highlight`, `levelbar block`).

## Decisions

- One form: `w.x(content, options)` ([api.md](api.md)).
- **Behavior widgets** (`w.counter`, `w.meter`, `w.toggle`, `w.cycle`, `w.menu`, `w.actions`)
  package the shapes most widgets share.
- Every prop except `name`, `id`, `dropdown`, `status` and `on_*` may be a signal or function.
- **`status:` takes anything that answers the status protocol:** `[STATUS]()` (js/lunebar/
  status_protocol.js) returns `{ phase, error, failed_at }`, so a source, an async derive, a poll
  and an action are read alike and `widgets/runtime/status.js` checks no class.
- **`status:` shows async state the same way everywhere:** a class and a tooltip line;
  `w.panel`'s own `status` option is a wrapping line under its header instead, so the header and
  its actions are never dimmed.
- **Visibility tracking is one class, `ChildVisibility`:** `w.group`, `collapsing` (so
  `w.section`) and `w.panel`'s body wrap their range host with it; it listens to `notify::visible`
  on the direct children under `mount.owner` and exposes `has_visible` as a signal.
- **A widget's visibility is named gates on `Widget`:** `widget.gate(name, open)` and
  `widget.hold(name, on)`; it shows while `(every gate is open) || any hold`. The `visible` prop is
  the `prop` gate, a container's `ChildVisibility.gate` the `children` gate, and an open dropdown
  holds its anchor as `dropdown`, so `visible`, children and dropdown compose with no controller
  stripping a prop from the blueprint. Tooltip text, with `status`'s line after it, is read by one
  `tooltip_reader`; `anchor_host` (anchor.js) wraps a widget that can't anchor a popover.
- **`w.section(title, children, { flat })`:** a card (`.card`) by default; `flat` drops the card
  for a section inside another surface. Explicit, never inferred from nesting.
- State is expressed as classes; looks are CSS.
- Inputs are controlled: sliders and switches show their signal, not their own state, and set it
  when it's writable.
- A signal child whose value is `null`, `false` or `''` hides, as a static `null` is skipped.
- **`w.label(null)` hides:** a label whose text is `null` or `undefined` (a value or a signal's)
  hides, so it leaves no gap, unless given `visible`; `''` stays shown, a deliberate spacer.
- **Spacing is a step, never pixels:** `w.row`, `w.column`, `w.group` and `w.grid` take
  `gap: 'none' | 'xs' | 'sm' | 'md' | 'lg'` (or `null`), the class `.gap-<step>` whose
  `border-spacing` reads the theme's space scale, so `--density` applies. Without it a container
  keeps its role's default (`--module-gap`, `--dropdown-gap`, ...). GTK's `spacing` property is
  never set (GTK adds it to `border-spacing`); `w.flow`, whose GtkFlowBox ignores
  `border-spacing`, alone keeps a pixel `spacing`.
- **The button contract:** `w.button` and `w.icon_button` need a primary click action, `on_click`
  or a `dropdown` the left button opens, checked when the blueprint is made (so `lunebar check`
  reports it at its line). A middle or right click alone goes on `w.row`/`w.column`. `.clickable`
  (hover and pressed looks) comes only with a primary click action, not `on_scroll`: a hover
  promises a click, so a widget that only scrolls (the calendar's month, the workspaces) doesn't
  light up as a whole. A `w.button`
  without a `variant` option is ghost through its own class, `.default_variant` (toned, its text
  and hover take the tone), not `.variant-ghost`, whose surface and padding would beat a bar
  module's; `.button` pads it like a control, early in base.css so a component's padding wins.
- **A structured `tooltip`** (`{ title, detail, hints }`, each part text, a signal or a function,
  as is the whole) formats one way everywhere: `Title · detail`, then the hints on a line,
  `Click to … · middle-click to … · right-click to … · scroll to …`, always in that order and
  hyphenation, the first capitalized. A part that is `null` or `''` is left out. A plain string
  still works; `tooltip_markup` stays text only. The check is typed `object`: the full shape in
  the common props' union makes `w`'s type too complex for tsc.
- **A meter inside a module owns no hover:** `.module .meter.clickable` paints no background, so
  `w.volume`'s parts don't draw a box inside the module's pill.
- **`w.icon_button(icon, options)`** is the one icon-only control: a square hit target (24/28/32
  px by `size`, `md` by default), centered (`valign`/`halign: 'center'` unless given), so
  dropdowns don't hand-roll padded icon buttons.
- **`confirm` on a control** (`true | prompt | { prompt, timeout }`, needs `on_click` and no
  left-button dropdown, which would take the click): the first click arms through `bar.arming()`
  (3 s by default), adding `.armed`, the prompt as the tooltip and the arming line along the
  content's bottom (an overlay, so the size doesn't jump; it sits inside the button's padding,
  whose size CSS can't tell it); a second click within the timeout runs `on_click`. While armed,
  the tooltip props and `status` keep their latest value and show it again on disarming. The
  arming belongs to the mount's owner, which frees its timers and widgets.
- **Widgets and their listeners take their owner explicitly:** `new Widget(owner, type, props)` and
  `widget.on(owner, event, fn)`; build code uses `mount.widget()` and `mount.on()`, so what a
  widget belongs to never depends on the effect that happens to be running (a `w.each` row's).
- **Polymorphic parts render a button only with `on_click`:** `w.item`'s row (`.line`), `w.level`'s
  icon badge (`.mute`, a button only with a writable `muted`, its tooltip `'Mute'`/`'Unmute'`) and
  `w.message`'s main area (`.open`) are plain boxes otherwise, so nothing without an action shows
  hover or press.
- **`w.item` is the one row:** Wi-Fi networks, VPN profiles, menus and `w.actions` are built from
  it, so padding, alignment, truncation and errors match. Its lead is `icon` (a `null` value hides
  it), `mark: 'check' | 'radio'` (fixed; a check stays laid out while unchecked, `.unchecked`,
  so rows align), or a widget (`lead`); one at most. The title and subtitle cut at `max_chars`
  (40), the full text then the row's tooltip. `trailing` takes widgets in a `.trailing` slot that
  hides while all it holds is; `error` is a wrapping line under the row, none while `null`;
  `confirm` is `w.button`'s and needs `on_click`; `tone` is on the root, so `.item.tone-*` and
  `--tone` reach its children.
- Structure primitives (`w.each`, `w.show`, `w.match`) insert children, not widgets.
- **Common layouts are parts** (`w.panel`, `w.header`, `w.section`, `w.facts`, ...), styled by
  `base.css`, so a user's dropdown matches the built-ins.
- **`w.define` makes a widget with options**, checked as a primitive's and taking the common props;
  the parts are written with it, and users share widgets with it. Its `setup` makes what
  every mount of one call shares, such as a poll, so two bars don't fetch twice.
- Animation is CSS plus `w.revealer`/`w.stack` transitions; no JS property animation.

## The rest

Common props, primitives, behavior widgets, parts, `w.define` and the `status:` prop are the docs
site's reference: [docs/widgets.html](../widgets.html). The internals worth keeping here:

- The common props are closed sets; each value becomes the class `<prop>-<value>` (`.tone-danger`),
  so `tone` sets `--tone` through base.css, not through JS.
- A reactive prop's signal or function passes at the call, and each value it produces is checked,
  a bad one logged at the call. `fixed` names the ones that aren't reactive (options by name,
  content by index): callbacks, children and the writable signals an input sets.
- **One call pipeline:** `blueprint.define` and `w.define` check a call through the same
  `check_call` (each prop's check, the `tooltip`/`tooltip_markup` conflict, then the widget's own
  `check`), with the checks made once per widget, not per call. A `w.define` blueprint keeps its
  content and `setup`'s result on the `Blueprint` itself (`content`, `shared`; `with_props` carries
  them to a copy), not in side tables.
- **Reactive values are checked when read:** `render` gets each reactive content argument and
  option that can fail its check (not `any`) as a derive (or, for a function, a function over one)
  that checks what it produces, once per change, and logs a bad one at the call. It adds no effect
  of its own. A writable signal's wrapper forwards `set`, `update` and `toggle`.
- Lunebar's own widgets give `w.define` a `check` over the content and options together
  (`needs_setter('on_toggle')` for `w.toggle`, `needs_setter('on_change')` for `w.cycle`), so a
  read-only signal with no handler throws at the call and `lunebar check` catches it.
- `w.define`'s `setup` runs once per call, after the checks, under the caller's owner; what it
  returns is shared by every mount of that call (one poll for every bar). `render` runs once per
  mount under its owner, and may return `null` to build nothing at all.
- Controlled inputs: `w.slider` and `w.switch` set a writable value (a state, a service's writable
  field, a `fields()` field); `on_change`/`on_toggle` replaces that, and with neither and a
  read-only value the call throws.
