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

base.css never declares a public colour. On each context root (`:root`, `window.bar`,
`popover.dropdown`, `.section`) it computes a private `--_*` with the public name as its fallback,
and the rules read only `--_*`:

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
| `--radius-sm`, `--radius`, `--radius-lg` | 4, 8, 12 px | Corners |
| `--duration`, `--easing` | `150ms`, `ease-out` | Transitions; a theme sets `--duration: 0` under reduced motion |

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

On the bar, `--bar-hover-bg` and `--bar-pressed-bg` override the hover and pressed backgrounds
(falling back to the global ones), so the bar and dropdowns can differ without a selector.

`selected` is the one current-item state: the active workspace, the open module, the current
choice, the calendar's today and the playing output move onto it from their own classes with the
built-ins (#273).

### The bar and dropdown

The bar is four nested layers (`window.bar` → `box.left`/`box.center`/`box.right` → `box.group` →
`.module`), each with its own surface variables, so a theme picks the bar's form without a
selector; everything is transparent by default except the bar itself:

| Layer | Variables |
| --- | --- |
| Bar | `--bar-bg` (default `alpha(--surface, --bar-opacity)`), `--bar-opacity` (0.9, 0.7 with `.blur`), `--bar-fg`, `--bar-border`, `--bar-radius`, `--bar-shadow`, `--bar-padding-x` (6 px), `--bar-padding-y`, `--bar-font-size`, `--bar-font-weight` |
| Section | `--section-bg`, `--section-border`, `--section-radius`, `--section-shadow`, `--section-padding`, `--section-gap` (4 px) |
| Group | `--group-bg`, `--group-border`, `--group-radius`, `--group-shadow`, `--group-padding` (bar-scoped, on `window.bar box.group`); `--group-gap` (4 px) spaces a group's children wherever one appears |
| Module | `--module-bg`, `--module-hover-bg`, `--module-open-bg`, `--module-selected-bg`, `--module-fg`, `--module-radius`, `--module-padding-x` (8 px), `--module-gap` |

- **Full-width bar:** `--bar-bg` set, the rest transparent (the default).
- **Floating bar:** plus `--bar-radius`, `--bar-shadow`, `--bar-border`, and the bar's `margin`.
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

Dropdowns (`popover.dropdown > contents`): `--dropdown-bg` (default
`alpha(--surface, --dropdown-opacity)`), `--dropdown-opacity` (0.95), `--dropdown-border`
(`1px solid alpha(--text, 0.1)`), `--dropdown-radius` (`var(--radius-lg)`), `--dropdown-shadow`
(`0 6px 18px alpha(black, 0.35)`), `--dropdown-padding` (12 px), `--dropdown-animation`
(`dropdown_in`) and `--dropdown-duration` (150 ms).

A `@define-color` palette maps in with `:root { --accent: @accent; }`. `lunebar init` writes a
matugen template (`matugen/colors.css`) producing `colors.css` for `style.css` to import; it sets
the public names from Material roles and leaves `--success` and `--warning` to the theme.

**Light and dark:** Lunebar sets each provider's `prefers-color-scheme` from
`gtk-interface-color-scheme` and updates it on change, so the default theme carries both variants
with `@media (prefers-color-scheme: light)`, and base.css re-tunes the derived greys and surfaces
for a light scheme.

## Classes and the node tree

```text
window.bar.<bar name>[.blur][.<class>…]
└── box                                      (GtkCenterBox)
    ├── box.left / box.center / box.right
    │   ├── <node>.module.<type>[.<name>][.clickable][.open][.<state>…]
    │   └── box.group > <node>.module…
popover.dropdown.<widget name>[.<class>…]      (child of its anchor in the CSS tree)
└── contents > scrolledwindow.dropdown_scroll > …
tooltip                                        (its own surface)
```

| Class | On | When |
| --- | --- | --- |
| `bar`, bar name, `class` | Bar window | Always |
| `blur` | Bar window | Blur is on |
| `module` | Each section or group child | Always |
| `group` | `w.group` | Always |
| `row`, `column` | `w.row`, `w.column` | Always |
| `own_spacing` | `w.row`, `w.column`, `w.group` given `spacing` | Always |
| type and `name` | Built-ins; `name` on any widget | Always |
| `clickable` | Widgets with click, scroll or dropdown | Always |
| `open` | Anchor, tray item, taskbar icon | While its dropdown is open |
| `error` | A widget whose callback threw | Until it next succeeds |
| `pending`, `failed`, `stale` | A widget with `status:` | As its source stands ([widgets.md](widgets.md#status)) |
| `status_line` | The line `status:` puts above a dropdown's content | Always |
| `dropdown`, name, `class` | Popover | Always |

**State vocabulary** for custom widgets too: `.active`, `.focused`, `.urgent`, `.empty`, `.muted`,
`.off`, `.warning`, `.critical`, `.charging`, `.connected`, `.playing`. The base colours them from
the palette.

**Spacing** between a box's children is the theme's: `base.css` gives `.row` and `.column` a
`border-spacing` (6px) that a widget's own rule overrides (`.section`, `.volume`), and so does a
theme or `style.css`. The `spacing` prop replaces it for one box: GTK adds the property to
`border-spacing`, so such a box is `.own_spacing`, which `base.css` sets to none. The default rule
comes first and has one class, so any rule naming a widget wins; it can't be bar-only, as a
dropdown sits inside `window.bar` and `window.bar .row` would outrank the dropdown's own rules.

The bar uses the system font with `tabular-nums`. Dropdowns inherit from their anchors; tooltips
are separate surfaces.

## Hot reload

A changed file parses into a new provider that replaces the old one only if it parsed (at startup
it applies with errors logged). Lunebar reads `@import` lines itself to watch imported files, so
matugen rewriting `colors.css` restyles at once. Ways to change the look at runtime:

| What | How |
| --- | --- |
| Light or dark | Followed automatically |
| Generated palette | matugen or pywal rewrites `colors.css` |
| Whole theme | `theme` from a signal |
| Preset (shape, style) | Bar `class` from a signal, CSS per class |
| Continuous value | `bar.css` sets a custom property |

## What GTK CSS can't do

| Not in GTK CSS | Instead |
| --- | --- |
| `display: flex`, `grid`, `order`, `position` | Config layout: sections, `w.row`, `w.column`, `w.grid` |
| `gap` | `border-spacing` (the default for rows and columns), or the `spacing` prop |
| `width`, `height`, `max-width` | `min-width`, `min-height`; dropdown `max_height` |
| `:has()`, `:is()`, `:where()`, `:not(a, b)` | State classes; `:not()` takes one selector |
| Attribute selectors | Classes |
| `overflow` | `w.image` clips itself |
| Icon `width`/`height` | `-gtk-icon-size` |

Not possible yet: blur behind dropdowns (GTK doesn't expose ext-background-effect for popups;
Hyprland's `blurpopups` layer rule works), shadows past the bar's surface.
