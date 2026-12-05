# Theming

Styling is plain GTK CSS, reloaded in place on save. Colours and other tokens are CSS custom
properties (`--accent`, `var(--accent)`), so a palette is a short file that matugen or pywal can
generate, and a palette can be scoped to one bar or swapped by toggling a class. Settled in #15;
the GTK behaviour below was checked on GTK 4.24 with GJS scripts, in headless Sway.

**Minimum GTK: 4.20.** Custom properties need 4.16; `@media (prefers-color-scheme)` and the CSS
provider's colour-scheme property need 4.20 (Fedora 43, Ubuntu 26.04).

## What sits under Lunebar's CSS

GTK applies style providers by priority, a higher one winning whatever the selectors'
specificity. Lowest first:

| Layer | Priority | Notes |
| --- | --- | --- |
| GTK's built-in theme (`Default`) | theme | Pinned; follows the colour scheme (below) |
| `~/.config/gtk-4.0/gtk.css` | `USER` (800) | GTK loads it for every GTK4 app; there's no way to skip it |
| Lunebar's base stylesheet | `USER + 1` | Embedded: the bar's structure and states. `base_style: false` drops it |
| The default palette | `USER + 2` | Embedded: the built-in `default` theme, under every theme ([Themes](#themes)) |
| The theme | `USER + 3` | `themes/<name>/theme.css`; none when the theme is the built-in `default` |
| The config folder's `style.css` | `USER + 4` | Loaded when it exists, without being named; personal tweaks |
| `bar.css` from config code | `USER + 5` | One provider per call; for values that change at runtime ([api.md](api.md#generated-css)) |

**Decision: pin GTK's built-in theme.** Lunebar sets `gtk-theme-name` to `Default` on its own
`GtkSettings`, and removes `GTK_THEME` from its environment at startup, since the variable
overrides that setting; processes it starts (`bar.exec`, `bar.spawn`) get the original
environment. So the bar looks the same on every machine, as named icons do
([icons.md](icons.md)), and the base stylesheet and the CI screenshot tests style one known
theme. Third-party themes on a plain GTK4 app aren't safe: with `GTK_THEME=adw-gtk3-dark` (which
expects libadwaita) a label came out as dark text on the dark theme. The built-in theme hardcodes
its colours (its `@define-color` names are only exported, not used by its own rules), so recolouring
it means overriding each accent-coloured widget: the base stylesheet does that for every primitive
in [widgets.md](widgets.md) (sliders, switches, level bars, check buttons, the calendar, spinners).

Rejected:

- **Following the system's GTK theme.** It makes the bar's look depend on a theme Lunebar never
  tested, and most GTK4 themes target libadwaita. An option for it can come later if asked.
- **A reset (`* { all: unset; }`).** GTK supports it, but the base stylesheet would then have to
  rebuild every widget's geometry and states (slider knobs, switch tracks, focus rings, the
  calendar). Pinning the theme gives the same predictability for far less CSS.

**Decision: Lunebar's CSS sits above `gtk.css`.** At `USER + 1` and up it wins wherever both
set a property; what `gtk.css` sets and Lunebar doesn't (a global font, say) still applies, and the
theming guide says so. Loading at the usual application priority would put `gtk.css` above the
user's own `style.css`, which is surprising. Hiding `gtk.css` with another `XDG_CONFIG_HOME` would
move every library's config too.

**Decision: user CSS always beats the base stylesheet.** Separate priorities mean a user's
`.module:hover` wins over the base's more specific `window.bar .module.clickable:hover`, so editing
`style.css` always shows. The cost: a broad user rule (`label { color: white; }`) also overrides the
base's state colours, as it would in any stylesheet the user owns.

`base_style: false` ([config.md](config.md#top-level-keys)) leaves the pinned GTK theme with the
palette, the theme and `style.css`, for styling from scratch; the base's shape tokens (`--radius`,
the opacities) go with it.

## Themes

**Decision: a theme is a folder, named by the config's `theme` key** (default `'default'`).
Lunebar loads `themes/<name>/theme.css` from the config folder, else the built-in theme of that
name; the theme's own files come in through `@import`, so the theme decides their order. An unknown
name is logged and the current theme stays.

```
~/.config/lunebar/themes/nord/
├── theme.css      // @import "modules.css"; :root { --accent: #88c0d0; --surface: #2e3440; }
└── modules.css
```

**Decision: themes are easy to write.** The built-in `default` theme is the palette, and it loads
under every theme, so a theme sets only what it changes: `:root { --accent: #88c0d0; }` is a whole
theme. It also means the base never meets an undefined colour: GTK doesn't map a bar whose
background is `alpha(var(--surface), ...)` with `--surface` unset.

**Decision: `style.css` needs no key.** The config folder's `style.css`, when it exists, loads
above the theme, for personal tweaks that survive switching themes (and a matugen `colors.css`
imported from it). Creating or deleting it applies at once. Rejected: a `style` list of files,
which `theme` plus `@import` covers with less to learn.

`theme` takes a signal too, so switching themes at runtime swaps the theme's provider in place:
`theme: bar.persist('theme', 'nord')`, set from IPC or a picker dropdown.

## Palette and tokens

**Decision: CSS custom properties, not `@define-color`.** They cascade, so a palette can be set
for one bar (`window.bar.laptop { --accent: ... }`) or one dropdown, and switching palettes at runtime
is toggling a class. They pass into dropdowns (a popover's CSS node is a child of its anchor), work
inside GTK's `alpha()` and in `color-mix()`, and can hold lengths and numbers as well as colours.
libadwaita moved to them in 1.6. A palette written with `@define-color` (an existing matugen
template) still works through a mapping: `:root { --accent: @accent; }`. The reverse fails:
`@define-color` can't reference a `var()`.

The default theme defines the colours on `:root`, which matches every bar window and, through
inheritance, its dropdowns; the base stylesheet defines the shape tokens (radii, opacities). Names
are kebab-case, as CSS properties are.

| Property | Role | Default dark (Catppuccin Mocha) |
| --- | --- | --- |
| `--surface` | The bar and dropdown cards | `#1e1e2e` |
| `--surface-sunken` | A tile set into a card; a slider's track | `#181825` |
| `--surface-raised` | Hover, a selected row, a chip | `#313244` |
| `--text` | Text and icons | `#cdd6f4` |
| `--text-dim` | Secondary text | `#a6adc8` |
| `--text-muted` | Off, muted, empty | `#6c7086` |
| `--accent` | Active workspace, slider fill, switches, focus | `#cba6f7` |
| `--on-accent` | Text and icons on an accent fill | `#1e1e2e` |
| `--success` | Charging, connected | `#a6e3a1` |
| `--info` | Informational tints | `#89b4fa` |
| `--warning` | `.warning` | `#f9e2af` |
| `--danger` | `.critical`, `.urgent`, `.error` | `#f38ba8` |
| `--radius-sm`, `--radius`, `--radius-lg` | Marks; rows, chips and modules; dropdown cards | `4px`, `8px`, `12px` |
| `--bar-opacity` | The bar background's alpha | `0.9` (`0.7` with `.blur`) |
| `--dropdown-opacity` | A dropdown card's alpha | `0.95` |

The defaults are Catppuccin Mocha and, under `prefers-color-scheme: light`, Latte (both MIT).
Everything else in the base stylesheet derives from these (`color-mix(in srgb, var(--accent) 15%,
transparent)` for a tinted hover), so a theme only sets the table's colours it changes.

A matugen template (`~/.config/matugen/templates/lunebar.css`, written to
`~/.config/lunebar/colors.css` and imported from `style.css`):

```css
:root {
  --surface: {{colors.surface.default.hex}};
  --surface-sunken: {{colors.surface_container_lowest.default.hex}};
  --surface-raised: {{colors.surface_container_high.default.hex}};
  --text: {{colors.on_surface.default.hex}};
  --text-dim: {{colors.on_surface_variant.default.hex}};
  --text-muted: {{colors.outline.default.hex}};
  --accent: {{colors.primary.default.hex}};
  --on-accent: {{colors.on_primary.default.hex}};
  --danger: {{colors.error.default.hex}};
}
```

`lunebar init` writes this template next to the starter `style.css` (#59).

## Light and dark

GTK evaluates `@media (prefers-color-scheme: dark)` against each CSS provider's own
`prefers-color-scheme` property, which defaults to "no preference" (light) and does not follow the
system by itself; libadwaita sets it for its apps. Lunebar sets it on every provider it loads from
`GtkSettings:gtk-interface-color-scheme` (the settings portal's colour scheme) and updates them when
that changes, so palettes can carry both variants:

```css
:root { --surface: #1e1e2e; --text: #cdd6f4; }
@media (prefers-color-scheme: light) { :root { --surface: #eff1f5; --text: #4c4f69; } }
```

The pinned built-in theme follows the same setting (its dark and light variants). A palette with
no media query (matugen generates one scheme) applies in both.

## Classes and the node tree

**Decision: Lunebar's own classes are snake_case**, the same spelling as names and options
everywhere else (`.focused_window`, `.mic_muted`, `.stay_awake`), so the class for a widget's
`name` or type is that name unchanged. A class that carries a value from outside keeps that value's
spelling: the power profile's `.power-saver` is power-profiles-daemon's name. GTK's own node names
and classes keep GTK's spelling (`scale trough highlight`, `popover.background`).

```text
window.bar.<bar name>[.blur][.<class>…]
└── box                                      (a GtkCenterBox, whose node is `box`)
    ├── box.left
    ├── box.center
    └── box.right
        ├── <node>.module.<type>[.<name>][.clickable][.open][.<state>…]
        └── box.group
            └── <node>.module.<type>…
popover.dropdown.<widget name>[.<class>…]      (a child of its anchor in the CSS tree)
├── arrow                                      (only with arrow: true)
└── contents
    └── scrolledwindow.dropdown_scroll
        └── …the content
tooltip                                        (its own surface: not under window.bar)
```

| Class | Set on | When |
| --- | --- | --- |
| `bar`, the bar's name, its `class` | The bar window | Always. `class` accepts a signal, so a theme switcher can toggle classes |
| `blur` | The bar window | Blur is on (`blur` option and `caps.blur`; [capabilities.md](capabilities.md#blur)) |
| `module` | Each child of a section or group | Always: the hook for a pill per widget |
| `group` | `w.group` | Always |
| The type (`clock`, `focused_window`) and the `name` | Built-ins; `name` on any widget | Always |
| `clickable` | Any widget with `on_click`, `on_scroll` or a dropdown | So hover styles only interactive widgets |
| `open` | A dropdown's anchor, a tray item or taskbar icon with its menu open | While open |
| `error` | A widget whose callback threw | Until it next succeeds ([architecture.md](architecture.md)) |
| `glyph` | A Nerd Font icon label | Always ([icons.md](icons.md)) |
| `dropdown`, the widget's `name`, its `class` | The popover | Always |

**State vocabulary.** The state classes each built-in sets are in [builtins.md](builtins.md). They
share one vocabulary, which custom widgets should reuse so the base stylesheet and shared themes
colour them too: `.active`, `.focused`, `.urgent`, `.empty`, `.muted`, `.off`, `.warning`,
`.critical`, `.charging`, `.connected`, `.playing`. The base stylesheet colours `.warning` with
`--warning`; `.critical`, `.urgent` and `.error` with `--danger`; `.muted`, `.off` and `.empty` with
`--text-muted`; `.charging` with `--success`; and an active or focused workspace with an `--accent`
fill.

**Fonts.** The base stylesheet sets no font family or size: the bar uses the system font (the
portal's `font-name`). It sets `font-variant-numeric: tabular-nums` on the bar, so clocks and
percentages don't jitter. A font set on `window.bar` reaches the dropdowns, which inherit from their
anchors; tooltips are separate surfaces, so the base styles `tooltip` on its own, and whether
`:root` properties reach them is to be checked in phase 1.

**Transparency.** The bar window's own background is transparent; the base draws
`alpha(var(--surface), var(--bar-opacity))` on it and lowers the opacity under `.blur`, so a theme is
translucent where the compositor blurs and readable where it doesn't. Dropdown cards use
`--dropdown-opacity`; there is no blur behind them (below).

## Base stylesheet sketch

Embedded as `resource:///dev/lunebar/data/style/base.css` (`data/style/base.css`); this is its
shape. It sets no `min-height` on the bar: GTK never sizes a window below its CSS minimum, which
would override a bar's `height`, so a bar without one takes its content's height and the default
config sets `height: 30`.

The colours are in the default theme (`data/themes/default/theme.css`): the table above on `:root`,
and Latte under `@media (prefers-color-scheme: light)`.

```css
:root {
  --radius-sm: 4px; --radius: 8px; --radius-lg: 12px;
  --bar-opacity: 0.9; --dropdown-opacity: 0.95;
}

window.bar {
  background: alpha(var(--surface), var(--bar-opacity));
  color: var(--text);
  font-variant-numeric: tabular-nums;
}
window.bar.blur { --bar-opacity: 0.7; }
window.bar > box { padding: 0 6px; }
window.bar box.left, window.bar box.center, window.bar box.right, box.group { border-spacing: 4px; }

.module { padding: 0 8px; border-radius: var(--radius); transition: background-color 150ms; }
.module.clickable:hover, .module.open { background: var(--surface-raised); }

.warning { color: var(--warning); }
.critical, .urgent, .error { color: var(--danger); }
.muted, .off, .empty { color: var(--text-muted); }
.charging { color: var(--success); }
.workspaces button.active { background: var(--accent); color: var(--on-accent); }

popover.dropdown > contents {
  background: alpha(var(--surface), var(--dropdown-opacity));
  color: var(--text);
  border-radius: var(--radius-lg);
  padding: 12px;
  animation: dropdown_in 150ms ease-out;
}
@keyframes dropdown_in { from { opacity: 0; } to { opacity: 1; } }

scale trough { background: var(--surface-sunken); }
scale trough highlight, levelbar block.filled { background: var(--accent); }
levelbar block.filled.warning { background: var(--warning); }
levelbar block.filled.critical { background: var(--danger); }
graph { min-width: 40px; min-height: 16px; color: var(--accent); }
graph > .reference { color: var(--text-muted); }
switch:checked { background: var(--accent); }
/* … check buttons, calendar, spinner, separators, tooltip */
```

## Hot reload and theme switching

CSS reloads in place ([architecture.md](architecture.md)): the file goes into a new provider, which
replaces the old one only if it parsed. At startup there is nothing to keep, so a file applies with
its errors, each logged at its file and line. GTK doesn't report which files an `@import` pulled in, so
Lunebar reads the `@import` lines itself to watch the imported files too; matugen rewriting
`colors.css` restyles the bar at once.

Ways to change the look at runtime, none of which restarts the bar:

| What changes | How |
| --- | --- |
| Light or dark | The system's colour scheme, followed automatically (above) |
| A generated palette | matugen or pywal rewrites `colors.css`; the watch reloads it |
| The whole theme | `theme` from a signal; the theme's provider is swapped ([Themes](#themes)) |
| A preset within a theme (shape, style) | A class on the bar from a signal, with CSS per class |
| A continuous value (transparency, an album-art colour) | `bar.css` sets a custom property from a signal |

A theme switcher like the reference's (palettes, shapes and styles cycled over IPC, a transparency
slider) is a few lines of config. `bar.persist` keeps the picks across config reloads, which happen
on every edit, and across restarts ([api.md](api.md#saved-state)):

```js
const theme = bar.persist('theme', 'nord');
const look = bar.persist('look', { shape: 'leaf', style: 'filled' });
const transparency = bar.persist('transparency', 0.4);

bar.ipc.on('theme', (name) => theme.set(name));
bar.ipc.on('look', (key, value) => look.update(l => ({ ...l, [key]: value })));
bar.css(() => `:root { --bar-opacity: ${1 - transparency.get()}; }`);

export default {
  theme,                                   // themes/nord/theme.css, themes/mocha/theme.css, ...
  bars: {
    main: {
      class: look.map(l => [`shape_${l.shape}`, `style_${l.style}`]),
      // …
    },
  },
};
```

```css
/* style.css: shapes and styles that work with any theme */
.shape_leaf .module  { border-radius: var(--radius-lg) 0; }
.style_glow .module  { box-shadow: 0 0 8px alpha(var(--accent), 0.55); }
```

`lunebar msg call theme nord` restyles the bar at once, and a picker dropdown sets the same
signals. Dropdowns follow the bar's classes, being under their anchors in the CSS tree; tooltips
are separate surfaces, so palettes meant to reach them go on `:root` through `bar.css` (whether
`:root` reaches tooltips is the phase 1 check above).

## Matching the Quickshell look

Checked against the reference theme (`theme/Theme.qml`, `components/StyleShadow.qml`): every
palette, shape and style it offers has a direct CSS form.

| Reference | GTK CSS |
| --- | --- |
| Leaf, mirrored, drop, sharp shapes | Per-corner `border-radius: 12px 0 12px 0` |
| Filled and outline styles | `background`; `border: 1px solid alpha(var(--accent), 0.6)` |
| Glow | `box-shadow: 0 0 8px alpha(var(--accent), 0.55)` |
| Brutalist (offset block in the accent) | `box-shadow: 2px 2px 0 var(--accent)` |
| Elevated | `box-shadow: 0 2px 8px alpha(black, 0.6)` |
| Transparency slider | `bar.css` sets `--t` from a persisted signal; CSS uses `alpha(var(--surface), calc(1.25 - var(--t)))` |
| Bounce easing | `cubic-bezier(0.55, -0.68, 0.48, 1.682)` |
| Active workspace growing | `transition: min-width 250ms` on `.active` |
| Gradient bars (weather) | `linear-gradient(…)` |

Gaps:

- **Blur behind dropdowns.** The reference's popups are layer surfaces with a blur region; Lunebar's
  are xdg_popups, and GTK doesn't expose ext-background-effect for them. Hyprland can blur them with
  its `blurpopups` layer rule on the `lunebar` namespace; setting the effect on the popover's surface from Lunebar
  is a follow-up.
- **Rounded clipping** of album art and thumbnails: GTK CSS has no `overflow`. `w.image` clips its
  picture to its own `border-radius` (GTK's widget overflow, set by Lunebar), so CSS rounds it.
- **Sparkline fills** are drawn by `w.sparkline`; their colours come from CSS ([widgets.md](widgets.md)).
- **Shadows past the bar's edge** are cut off by the bar's surface, as in the reference.

## What GTK CSS can't do

The theming guide carries this table, and `lunebar check` adds the hint to GTK's parse error
(GTK rejects unknown properties and selectors, with file and line).

| Not in GTK CSS | Instead |
| --- | --- |
| `display: flex`, `grid`, `order`, `position` | Layout is the config: sections, `w.row`, `w.column`, `w.grid` (next section) |
| `gap` | `border-spacing` on the box, or the `spacing` prop |
| `width`, `height`, `max-width` | `min-width`, `min-height`; the dropdown's `max_height` option |
| `:has()`, `:is()`, `:where()`, `:not(a, b)` | A state class set by the widget; `:not()` takes one selector |
| Attribute selectors (`[foo]`) | Classes |
| `overflow` | `w.image` clips itself; other clipping is not offered |
| Sizing icons with `width`/`height` | `-gtk-icon-size`, one of GTK's own `-gtk-` properties |

## Layout lives in the config; looks live in CSS

GTK CSS styles widgets but can't arrange them. It has no `display: flex`, `grid`, `order` or `position`; placement comes from GTK container widgets, which `init.js` creates.

| `init.js` (layout) | `style.css` (looks) |
| --- | --- |
| Which modules exist, and in which section (left, center, right) | Bar background, transparency, corner radius |
| Their order, and which ones are grouped together | Spacing, padding, sizes |
| A row or a column (e.g. two-line stats) | Colors per state (`.battery.charging`, `.github.alert`) |
| What a dropdown contains, and in what arrangement | Dropdown card style, hover effects, transitions |
| Per-monitor differences | Fonts and icon sizes |

Moving the clock from center to right is a config edit:

```js
center: [],
right:  [w.clock(), w.tray()],
```

Making it bold and accent-colored, with a pill on hover, is pure CSS:

```css
.clock        { font-weight: bold; color: var(--accent); }
.clock:hover  { background: alpha(var(--accent), 0.15); border-radius: 999px; }
```

Consequence: a shared theme (a CSS file) can restyle a bar completely but can't rearrange it; sharing a layout means sharing config. If themes should also change layout, a theme would need a layout section in the config. Only web technology has CSS that does layout, at a much higher memory cost.
