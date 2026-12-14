# Theming

Plain GTK CSS, reloaded in place on save. Minimum GTK 4.20 (custom properties need 4.16;
`prefers-color-scheme` on providers needs 4.20).

## Decisions

- **Pin GTK's built-in theme** (`Default`; `GTK_THEME` removed from the bar's environment, restored
  for children), so the bar looks the same everywhere. Following the system theme and a
  `* { all: unset }` reset were rejected.
- **Lunebar's CSS sits above `~/.config/gtk-4.0/gtk.css`,** and user CSS always beats the base
  stylesheet (separate provider priorities, regardless of specificity).
- **A theme is a folder** named by the config's `theme`; the built-in `default` palette loads under
  every theme, so a theme sets only what it changes.
- **`style.css` needs no key:** it loads above the theme when it exists.
- **CSS custom properties, not `@define-color`:** they cascade into dropdowns, scope to one bar,
  and work in `alpha()` and `color-mix()`.
- **Lunebar's classes are `snake_case`;** values from outside keep their spelling (`.power-saver`).
- **Layout lives in the config, looks in CSS:** GTK CSS has no flex, grid or positioning.
- **Styles and shapes are variables, not classes:** Quickshell's shape and style axes map onto
  `--shape-radius` and the surface variables, edge-aware through the bar's `position-*` class, so
  a theme is still only variables (#269).
- **Reduced motion is GTK's:** `gtk-enable-animations` turns CSS animations off; the
  `prefers-reduced-motion` query needs GTK 4.22, above the 4.20 lunebar targets.

## Provider layers

Lowest first; a higher priority wins whatever the specificity.

| Layer | Priority |
| --- | --- |
| GTK's built-in theme, pinned | theme |
| `~/.config/gtk-4.0/gtk.css` | `USER` (800) |
| Base stylesheet (`data/style/base.css`); `base_style: false` drops it | `USER + 1` |
| Default palette (`data/themes/default/theme.css`) | `USER + 2` |
| The theme (`themes/<name>/theme.css`) | `USER + 3` |
| The config's `style.css` | `USER + 4` |
| `bar.css` calls ([api.md](api.md#generated-css)) | `USER + 5` |

The base stylesheet recolours every primitive GTK's theme hardcodes (sliders, switches, level bars,
check buttons, spinner). It sets no font and no bar `min-height` (which would override a
bar's `height`).

## Themes

Lunebar loads `themes/<name>/theme.css` from the config folder, else the built-in theme of that
name; the theme pulls its own files in with `@import`. An unknown name is logged and the current
theme stays. `:root { --accent: #88c0d0; }` is a whole theme. `theme` takes a signal, so
`theme: bar.persist('theme', 'nord')` switches it in place.

## The theme contract

A theme sets variables; the base stylesheet derives everything else. Three layers:

- **Seeds** (`:root`, in the default theme): `--surface`, `--text`, `--accent`. Every other colour
  derives from these, so a three-colour theme is complete.
- **Tones and on-colours** (`:root`, in the default theme): `--info`, `--success`, `--warning`,
  `--danger` and `--on-accent`, `--on-info`, `--on-success`, `--on-warning`, `--on-danger`. No
  derivation gives a tone its meaning, so a theme sets them for exact hues.
- **Derived** (base.css): the greys, surfaces, tints and states, computed from the seeds.

base.css never declares a public colour, but `--glow` and `--drop-shadow` (below). On each context
root (`:root`, `window.bar`, `popover.dropdown`, `.section` and each `.surface-<level>`) it computes
a private `--_*` with the public name as its fallback, and the rules read only `--_*`:

```css
--_text-dim: var(--text-dim, mix(var(--text), var(--surface), 0.22));
```

So a theme sets a public name to override it (`--text-dim: #a9b1d6;`), and a seed overridden on a
bar or a dropdown re-derives every colour inside it. `--_*` is internal: themes and user CSS set
the public names, they never read `--_*`.

| Variable | Default | Role |
| --- | --- | --- |
| `--surface`, `--text`, `--accent` | seed | Bar and cards; text; active workspace, fills, switches |
| `--surface-sunken` | `mix(--surface, black, 0.2)` (0.03 light) | Tracks and inset tiles |
| `--surface-raised` | `mix(--surface, white, 0.09)` (black 0.13 light) | Hover and chips |
| `--track` | `--surface-sunken` | Slider, meter and progress tracks |
| `--text-dim` | `mix(--text, --surface, 0.22)` | Secondary |
| `--text-muted` | `mix(--text, --surface, 0.55)` | Off, muted, empty |
| `--text-faint` | `mix(--text, --surface, 0.75)` | Faintest text |
| `--info`, `--success`, `--warning`, `--danger` | default theme | `.info`; charging; `.warning`; `.critical`, `.urgent`, `.error` |
| `--on-accent`, `--on-info`, `--on-success`, `--on-warning`, `--on-danger` | default theme | Text drawn on each tone |
| `--glow`, `--drop-shadow` | `alpha(--accent, 0.5)`; `alpha(black, 0.35)` (0.15 light) | Shadow colours a theme composes into its own values (`--panel-shadow: 0 0 8px var(--glow)`); declared on `:root`, where a theme's values resolve |
| `--shadow-1`, `--shadow-2`, `--shadow-3` | `0 1px 3px`, `0 6px 18px`, `0 12px 32px` in `--drop-shadow` | Elevations: raised surfaces, dropdowns, overlays |
| `--radius-sm`, `--radius`, `--radius-lg` | 4, 8, 12 px | Corners |
| `--shape-radius` | unset | Four corners every surface takes (sections, groups, modules, `.surface-*`, dropdowns) instead of its own radius. `--shape-radius-top-bar` and `--shape-radius-bottom-bar` override it per bar edge, for shapes that hang from the bar |
| `--border-width` | 1 px | Outlines, the dropdown's and the overlay's borders |
| `--space`, `--density` | 4 px, 1 | `--space-1` … `--space-4` are 0.5, 1, 1.5 and 2.5 × `--space` × `--density`: row and column spacing, gaps, `size` padding. Set a step to override it alone |
| `--font-family`, `--font-size` | inherited | The bar's (`--bar-font-size` wins there) and the dropdowns' type |
| `--font-sm`, `--font-lg`, `--font-display`, `--font-caption` | 0.85, 1.2, 1.4, 1 em | `size: 'sm'`/`'lg'` and notes; the display and caption roles |
| `--weight-strong`, `--weight-display` | 700, 800 | Titles and `emphasis: 'strong'`; the display role |
| `--caption-case`, `--caption-tracking` | `none`, 0 | `text-transform` and `letter-spacing` of captions |
| `--icon-sm`, `--icon-md`, `--icon-lg` | 14, 18, 24 px | Icon size per `size` |
| `--track-height`, `--track-radius`, `--thumb-size` | 4 px, 999 px, 12 px | Slider, meter and progress tracks and the slider's thumb |
| `--duration`, `--easing` | `150ms`, `ease-out` | Transitions and the dropdown's animation. Under reduced motion GTK turns animations off itself (`gtk-enable-animations`) |

### The primitives

The common props are classes, painted by one rule each in base.css; a theme changes them with
variables, never a selector. `tone` sets `--tone` and `--on-tone` (inherited, so the nearest
`.tone-*` wins): `neutral` maps to `--text`/`--surface`, the rest to `--<tone>`/`--on-<tone>`.
Toned text and icons take the hue themselves; a toned container only passes it down. `variant`
reads `--tone`, the accent's with none set (`plain` the text, `tinted` a `--tinted-bg` wash,
`filled` a `--tone` background with `--on-tone` text, `outline` an `--outline-border`), and the
data primitives (graphs, progress, sliders, switches) fill with `var(--tone, var(--accent))`, their
tracks read `--track`. `emphasis` reads the greys (`--text-dim`, `--text-muted`, `--text-faint`),
or on toned text mixes the tone toward the surface by the same amounts; `size` and `surface` read
`--size-<n>-*` and the surface variables. Text roles are the classes `role-<role>`.

| State | Variables |
| --- | --- |
| `:hover` | `--hover-bg` (`--surface-raised`), `--hover-shadow` |
| `:active` (pressed) | `--pressed-bg` (`--surface-sunken`) |
| `:focus-visible` | `--focus-ring` (`alpha(--accent, 0.6)`) |
| `.selected` | `--selected-bg` (`alpha(--accent, 0.16)`), `--selected-fg` (`--accent`), `--selected-border` (border colour), `--selected-shadow` |
| `.disabled`, `:disabled` | `--disabled-opacity` (0.45) |
| `.pending`, `.stale`, `.failed` | `--pending-opacity` (0.6), `--pending-animation`, `--stale-opacity` (1), `--failed-opacity` (0.6) |

On the bar, `--bar-hover-bg`, `--bar-pressed-bg` and `--bar-density` override the hover and
pressed backgrounds and the density (falling back to the global ones), so the bar can be dense and
quiet while dropdowns stay roomy, without a selector. Sections and surfaces on the bar keep them;
dropdowns drop them.

Surfaces (`surface: 'panel'` and so on) each have `--<level>-bg`, `--<level>-border`,
`--<level>-radius` and `--<level>-shadow` for `panel`, `raised`, `sunken` and `overlay`. The radius
falls back to `--shape-radius`, then the level's own; the shadow to an elevation (`raised` 1,
`overlay` 3). Quickshell's styles are these variables, so they combine freely with any palette and
shape:

| Style | Variables |
| --- | --- |
| Filled | `--panel-bg` |
| Outline | `--panel-bg: transparent; --panel-border: var(--border-width) solid var(--accent)` |
| Glow | `--panel-shadow: 0 0 8px var(--glow)` |
| Elevated | `--panel-shadow: 0 2px 8px var(--drop-shadow)` |
| Brutalist | `--panel-shadow: 2px 2px 0 var(--accent)` |

A shadow on the bar's own modules is clipped by the bar's surface; `--shadow-room` pads inside it so
they show.

`selected` is the one current-item state: the active workspace, the open module, the current
choice, the calendar's today, the connected network, the mixer's default device, the power
profile's choice — the built-ins all use it (#273).

### The bar and dropdown

The bar is four nested layers (`window.bar` → `box.left`/`box.center`/`box.right` → `box.group` →
`.module`), each with its own surface variables, so a theme picks the bar's form without a
selector; everything is transparent by default except the bar itself:

| Layer | Variables |
| --- | --- |
| Bar | `--bar-bg` (default `alpha(--surface, --bar-opacity)`), `--bar-opacity` (0.9, 0.7 with `.blur`), `--bar-fg`, `--bar-border`, `--bar-edge-border` (only the edge facing windows: the bottom of a top bar), `--bar-radius`, `--bar-shadow`, `--bar-padding-x` (6 px), `--bar-padding-y`, `--bar-height` (a minimum; the `height` option wins), `--bar-gap` (each side of the centre section), `--bar-font-size`, `--bar-font-weight`, `--shadow-room` |
| Section | `--section-bg`, `--section-border`, `--section-radius`, `--section-shadow`, `--section-padding`, `--section-gap` (`--space-2`) |
| Group | `--group-bg`, `--group-border`, `--group-radius`, `--group-shadow`, `--group-padding` (bar-scoped, on `window.bar box.group`); `--group-gap` (`--space-2`) spaces a group's children wherever one appears |
| Module | `--module-bg`, `--module-hover-bg` (`--hover-bg`), `--module-open-bg`, `--module-selected-bg` (`--selected-bg`), `--module-fg`, `--module-border`, `--module-shadow`, `--module-radius`, `--module-padding-x` (8 px), `--module-gap` (`--space-3`, between its icon and text) |

The bar's window has the class `position-top` or `position-bottom`, which base.css uses to put
`--bar-edge-border` and `--shape-radius-*-bar` on the right side. The window is the layer surface
and clips what's outside it, so it stays clear and the bar is painted on `window.bar > box`, inside
`--shadow-room`: a theme sets `--bar-bg`, not a `window.bar` background.

- **Full-width bar:** `--bar-bg` set, the rest transparent (the default).
- **Floating bar:** plus `--bar-radius`, `--bar-shadow` (with `--shadow-room` for it to show),
  `--bar-border`, and the bar's `margin`.
- **Islands:** `--bar-bg: transparent` and `--section-bg`/`--section-radius` set.
- **Leaves:** `--bar-bg: transparent` and `--group-bg` set.

A shape is a `border-radius` value (corners in order top-left, top-right, bottom-right,
bottom-left); Quickshell's five map straight onto it:

| Shape | Value | Rounds |
| --- | --- | --- |
| sharp | `0` | none |
| rounded | `12px` | all |
| pill | `999px` | all, to a capsule |
| leaf | `12px 0 12px 0` | top-left and bottom-right |
| mirrored | `0 12px 0 12px` | top-right and bottom-left |
| drop | `0 12px 12px 12px` | all but the corner it hangs from |

A theme sets one with `--shape-radius`; a shape that hangs from the bar, such as drop, sets
`--shape-radius-bottom-bar` flipped (`12px 12px 12px 0`) for a bar on the bottom.

Dropdowns (`popover.dropdown > contents`): `--dropdown-bg` (default
`alpha(--surface, --dropdown-opacity)`), `--dropdown-opacity` (0.95), `--dropdown-border`
(`--border-width solid alpha(--text, 0.1)`), `--dropdown-radius` (`--shape-radius`, else
`--radius-lg`), `--dropdown-shadow` (`--shadow-2`), `--dropdown-padding` (12 px),
`--dropdown-gap` (`--space-3`, between the components of its content, `.dropdown_root`),
`--dropdown-min-width`, `--dropdown-animation` (`dropdown_in`; `pulse` and `spin` also ship) and
`--dropdown-duration` (`--duration`). Dropdowns take `--font-family` and `--font-size`, not the
bar's type.

A `@define-color` palette maps in with `:root { --accent: @accent; }`. `lunebar init` writes a
matugen template (`matugen/colors.css`) producing `colors.css` for `style.css` to import; it sets
the public names from Material roles and leaves `--success` and `--warning` to the theme.

**Light and dark:** Lunebar sets each provider's `prefers-color-scheme` from
`gtk-interface-color-scheme` and updates it on change, so the default theme carries both variants
with `@media (prefers-color-scheme: light)`, and base.css re-tunes the derived greys and surfaces
for a light scheme.

## Classes and the node tree

```text
window.bar.<bar name>.position-<top|bottom>[.blur][.<class>…]
└── box                                      (GtkCenterBox)
    ├── box.left / box.center / box.right
    │   ├── <node>.module.<type>[.<name>][.clickable][.open][.<state>…]
    │   └── box.group > <node>.module…
popover.dropdown.<widget name>[.<class>…]      (child of its anchor in the CSS tree)
└── contents > scrolledwindow.dropdown_scroll > viewport > <node>.dropdown_root
tooltip                                        (its own surface)
```

| Class | On | When |
| --- | --- | --- |
| `bar`, bar name, `class` | Bar window | Always |
| `position-top`, `position-bottom` | Bar window | The edge it sits on |
| `blur` | Bar window | Blur is on |
| `dropdown_root` | A dropdown's content | Always |
| `module` | Each section or group child | Always |
| `group` | `w.group` | Always |
| `row`, `column` | `w.row`, `w.column` | Always |
| `own_spacing` | `w.row`, `w.column`, `w.group` given `spacing` | Always |
| type and `name` | Built-ins; `name` on any widget | Always |
| `clickable` | Widgets with click, scroll or dropdown | Always |
| `open` | Anchor, tray item, taskbar icon | While its dropdown is open |
| `error` | A widget whose callback threw | Until it next succeeds |
| `pending`, `failed`, `stale` | A widget with `status:` | As its source stands ([widgets.md](widgets.md#status)) |
| `dropdown`, name, `class` | Popover | Always |

**Spacing** between a box's children is the theme's: `base.css` gives `.row` and `.column` a
`border-spacing` (6px) that a component's rule overrides (`.section`), and so does a
theme or `style.css`. The `spacing` prop replaces it for one box or grid: GTK adds the property to
`border-spacing`, so such a box is `.own_spacing`, which `base.css` sets to none. The default rule
comes first and has one class, so any rule naming a widget wins; it can't be bar-only, as a
dropdown sits inside `window.bar` and `window.bar .row` would outrank the dropdown's own rules.

The bar uses the system font with `tabular-nums`. Dropdowns inherit from their anchors; tooltips
are separate surfaces.

### The stable classes

The classes users may target in overrides ([#269](https://github.com/ankurs47/lunebar/issues/269)),
documented and kept across releases. Anything else in the node tree (box nesting, which GTK widget
renders a part) may change. A part class is scoped by its component: `.item .title` and
`.header .title` are separate hooks, and a theme or user rule should name the component.

| Kind | Classes |
| --- | --- |
| Components | `.header`, `.status_line`, `.section`, `.empty`, `.separator`, `.item`, `.level`, `.gauge`, `.table`, `.message`, `.stat`, `graph`, `.progress`, `.ranked`, `.button`, `.choices`, `.switch`, `.entry`, `.chip`; on the bar `.module`, `.strip`, `.toggle`, `.group`, and `left`/`center`/`right` sections |
| Parts | `.icon`, `.title`, `.subtitle`, `.caption`, `.body`, `.detail`, `.note`, `.display`, `.figure`, `.value`, `.key`, `.trailing`, `.lead`, `.actions`, `.choice`, `.track`, `.fill` |
| Roles | `.role-<role>` alongside the part class |
| Options | `.tone-<tone>`, `.emphasis-<level>`, `.variant-<variant>`, `.size-<size>`, `.surface-<level>` |
| States | `.selected`, `.disabled`, `.busy`, `.armed`, `.open`, `.expanded`, `.pending`, `.stale`, `.failed`, `.urgent`; GTK's `:hover`, `:active`, `:focus-visible`, `:checked` |
| Instances | the widget's name (`.battery`), `name:`, `class:` and `id:`; `popover.dropdown.<name>`; `window.bar.<bar name>`, `.top`/`.bottom`, `.blur` |

The state vocabulary remains for custom widgets (`.focused`, `.empty`, `.muted`, `.off`,
`.warning`, `.critical`, `.charging`, `.connected`, `.playing`, …), coloured from the palette; the
built-ins have moved onto the states and the tone classes above, their state classes left only as
hooks.

### The components' variables

Each component defaults from the global ones; a theme sets the global ones and overrides a
component only if it wants to. Every component takes `tone`, `emphasis`, `size` and `surface`
through to its primitives.

| Component | Variables |
| --- | --- |
| `.header` | `--header-icon-size`, `--header-icon-bg` (tinted by the tone), `--header-icon-radius`, `--header-icon-padding`, `--header-gap` |
| `.status_line` | `--status-padding`, `--status-bg`, `--status-radius`, `--status-font-size` |
| `.section` | `--panel-bg`, `--panel-border`, `--panel-radius`, `--panel-shadow`, `--panel-padding`, `--panel-gap` |
| `.empty` | `--empty-icon-size`, `--empty-padding`, `--empty-gap` |
| `.separator` | `--separator-color`, `--separator-margin` |
| `.item` | `--row-padding`, `--row-radius`, `--row-gap`, `--row-hover-bg`, `--row-selected-bg`, `--row-icon-size`, `--row-body-margin` |
| `.level` | `--level-gap`, `--level-names-gap` (between the name and its subtitle), `--level-mute-size`; the mute button reads the control variables, the slider the track variables |
| `.gauge` | `--gauge-gap`, `--gauge-label-width`; the track variables |
| `.table`, `.facts` | `--table-row-gap`, `--table-col-gap` (a grid's `border-spacing: <col> <row>`) |
| `.message` | `--message-padding`, `--message-gap`, `--message-accent`, `--message-icon-size`, `--message-actions-gap`; the panel variables |
| `.stat` | `--stat-gap`; the figure's role and size; the panel variables on `.compact` |
| `.ranked` | `--ranked-gap`, `--ranked-figure-width`; the track variables |
| `.choices` | `--choice-padding`, `--choice-radius`, `--choice-gap`; the selected state |
| `.switch` | `--switch-width`, `--switch-height`, `--switch-radius`; `--switch-track`, `--switch-track-hover`, `--switch-track-on`, `--switch-track-on-hover`; `--switch-thumb`, `--switch-thumb-on`, `--switch-thumb-size`, `--switch-thumb-margin`, `--switch-thumb-radius`, `--switch-thumb-shadow` |
| `.entry` | `--entry-bg`, `--entry-border`, `--entry-radius`, `--entry-padding`, `--entry-height`, `--entry-fg`, `--entry-focus-border` (the `--focus-ring` by default) |
| `.chip` | `--chip-padding`, `--chip-radius`, `--chip-gap`, `--chip-bg`, `--chip-fg`; the tint and fill variables |
| `.strip` | `--strip-gap`, `--strip-padding`, `--strip-radius`, `--strip-hover-bg`, `--strip-focused-bg`, `--strip-selected-bg`, `--workspace-width` (a workspace button's minimum width, so switching doesn't move the bar) |
| `.module` | `--module-bg`, `--module-hover-bg`, `--module-open-bg`, `--module-selected-bg`, `--module-fg`, `--module-border`, `--module-shadow`, `--module-radius`, `--module-padding-x`, `--module-gap` |
| `graph`, `.progress` | `--graph-height`, `--graph-stroke`; the track variables |
| Controls | `--control-bg`, `--control-hover-bg`, `--control-radius`, `--control-padding` (a level's mute, a message's actions); the armed state: `--armed-bg`, `--armed-fg` |

The calendar's month grid is the one one-off layout; its cells are controls sized by the
`min_width`/`min_height` props, using `selected` (today, filled in the accent) and
`emphasis: dim`/`faint`, so no theme targets it. A widget that needs something not on this list is
a missing component, not a reason to write widget CSS.

## Hot reload

A changed file parses into a new provider that replaces the old one only if it parsed (at startup
it applies with errors logged). Lunebar reads `@import` lines itself to watch imported files, so
matugen rewriting `colors.css` restyles at once. Ways to change the look at runtime:

| What | How |
| --- | --- |
| Light or dark | Followed automatically |
| Generated palette | matugen or pywal rewrites `colors.css` |
| Whole theme | `theme` from a signal |
| Preset (shape, style) | `bar.css` sets its variables (`--shape-radius`, `--panel-shadow`, `--shadow-room`) |
| Continuous value | `bar.css` sets a custom property |

## What GTK CSS can't do

| Not in GTK CSS | Instead |
| --- | --- |
| `display: flex`, `grid`, `order`, `position` | Config layout: sections, `w.row`, `w.column`, `w.grid` |
| `gap` | `border-spacing` (the default for rows and columns), or the `spacing` prop |
| `width`, `height`, `max-width` | the `min_width`, `min_height` props; dropdown `max_height` |
| `:has()`, `:is()`, `:where()`, `:not(a, b)` | State classes; `:not()` takes one selector |
| Attribute selectors | Classes |
| `overflow` | `w.image` clips itself |
| Icon `width`/`height` | `-gtk-icon-size` |

Not possible yet: blur behind dropdowns (GTK doesn't expose ext-background-effect for popups;
Hyprland's `blurpopups` layer rule works), shadows past the bar's surface.
