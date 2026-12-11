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

## Palette

Colours are on `:root` in the default theme; shape tokens in the base stylesheet. Defaults are
Catppuccin Mocha, Latte under `prefers-color-scheme: light`.

| Property | Role |
| --- | --- |
| `--surface`, `--surface-sunken`, `--surface-raised` | Bar and cards; tracks and inset tiles; hover and chips |
| `--text`, `--text-dim`, `--text-muted` | Text; secondary; off, muted, empty |
| `--accent`, `--on-accent` | Active workspace, fills, switches; text on accent |
| `--success`, `--info`, `--warning`, `--danger` | Charging; info; `.warning`; `.critical`, `.urgent`, `.error` |
| `--radius-sm`, `--radius`, `--radius-lg` | 4, 8, 12 px |
| `--bar-opacity`, `--dropdown-opacity` | 0.9 (0.7 with `.blur`), 0.95 |

A `@define-color` palette maps in with `:root { --accent: @accent; }`. `lunebar init` writes a
matugen template (`matugen/colors.css`) producing `colors.css` for `style.css` to import; it
sets the palette's colours from Material roles and leaves `--success` and `--warning` to the
theme.

**Light and dark:** Lunebar sets each provider's `prefers-color-scheme` from
`gtk-interface-color-scheme` and updates it on change, so palettes can carry both variants with
`@media (prefers-color-scheme: light)`.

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
