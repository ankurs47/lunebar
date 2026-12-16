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
- **Lunebar's classes are `snake_case`,** except a closed-set prop's `<prop>-<value>` (`.tone-danger`,
  `.gap-sm`, `.position-top`); values from outside keep their spelling (`.power-saver`).
- **Layout lives in the config, looks in CSS:** GTK CSS has no flex, grid or positioning.
- **Styles and shapes are variables, not classes:** Quickshell's shape and style axes map onto
  `--shape-radius` and the surface variables, edge-aware through the bar's `position-*` class, so
  a theme is still only variables.
- **Two zones, `.bar_root` and `.dropdown_root`:** a dropdown's popover is a CSS child of its
  anchor, so `window.bar <descendant>` rules leak into dropdowns. Rules for the bar's own layout
  (sections, the group surface) go by child combinators from `.bar_root`; everything else in
  base.css is unscoped. Only a section marks modules, passing through a group it holds (and a
  group in that), so `.module` never appears inside a module or a dropdown.
- **A grouped module reads `--group-module-*`:** the group already paints its surface, so leaves
  paints lone modules with `--module-bg` and clears it in groups, without a selector. They set
  private `--_module-*` that the `.module` rule reads, so its hover, open and selected rules still
  win by order.
- **base.css resets GTK's button chrome with a plain `button` rule:** its provider is above GTK's
  theme, so priority beats the theme and Lunebar's own classes beat the reset by specificity. A
  `window.bar button` reset outranked `.chip`, `.module`, `.selected` and the variants.
- **Each look prop owns its own variables:** `tone` sets only `--tone`/`--on-tone`; `variant`
  (`plain | ghost | tinted | filled | outline`), a state (`selected`, `armed`) or a component sets
  a control's private `--_bg`, `--_bg-hover` and `--_bg-active`, and one pair of `:hover`/`:active`
  rules, last in base.css, paints them. So a filled, tinted or selected control keeps its look
  under the pointer, and pressed always wins over hovered (`:hover:active` too). Every control
  resets them, so an ancestor's variant doesn't reach it. A component's own default (a strip's
  hover, a module's open and selected backgrounds) goes through a variable the control variables
  fall back to, never a more specific rule, so a variant on it still wins. Writing
  `color`/`background` from each prop at competing specificities made hovered filled controls
  unreadable.
- **`emphasis` mixes the color it's on:** toned or on a colored variant, it mixes that hue toward
  the surface, so a muted danger is a muted red, never gray.
- **`size` pads only controls, chips, ghosts and surfaces:** it sets `--_pad-x`/`--_pad-y` (with
  the type and icon sizes), which they read; an icon or label isn't indented. Every widget unsets
  them, so a size pads its own widget, not the buttons and chips inside it.
- **The surface ladder is ordered in both schemes:** sunken is always deeper than raised, so
  tracks show and pressed (sunken) is deeper than hovered (raised) in light mode too.
- **No pointer cursor from CSS:** GTK 4 has no `cursor` property; a hand cursor on controls needs
  `gtk_widget_set_cursor` in code (a follow-up).
- **The default theme is Drift, a look and not only a palette:** a see-through bar, one violet
  accent and the leaf shape (two round corners, two tight) on every surface, in variables only,
  with a light palette. It loads under every theme, so every colour in it derives from the seeds,
  and its leaf goes on each component's radius (`--module-radius`, `--row-radius`, ...), never
  on `--radius-*`, which themes compose into corners and so must stay one length. The surfaces
  that follow `--shape-radius` keep following it; the leaf is their fallback. Catppuccin Mocha
  and Latte as a bare palette were the default before.
- **Reduced motion is GTK's:** `gtk-enable-animations` turns CSS animations off; the
  `prefers-reduced-motion` query needs GTK 4.22, above the 4.20 lunebar targets.

## Provider layers

Lowest first; a higher priority wins whatever the specificity.

| Layer | Priority |
| --- | --- |
| GTK's built-in theme, pinned | theme |
| `~/.config/gtk-4.0/gtk.css` | `USER` (800) |
| Base stylesheet (`data/style/base.css`); `base_style: false` drops it | `USER + 1` |
| Default theme, Drift (`data/themes/default/theme.css`) | `USER + 2` |
| The theme (`themes/<name>/theme.css`) | `USER + 3` |
| The config's `style.css` | `USER + 4` |
| `bar.css` calls ([api.md](api.md#generated-css)) | `USER + 5` |

The base stylesheet recolors every primitive GTK's theme hardcodes (sliders, switches, level bars,
spinner). It sets no font and no bar `min-height` (which would override a
bar's `height`).

## Themes

Lunebar loads `themes/<name>/theme.css` from the config folder, else the built-in theme of that
name; the theme pulls its own files in with `@import`. An unknown name is logged and the current
theme stays. `:root { --accent: #88c0d0; }` is a whole theme. `theme` takes a signal, so
`theme: bar.persist('theme', 'nord')` switches it in place.

## The theme contract

The seeds, tones, derived variables, shapes, bar and dropdown variables, the node tree and the
stable classes are the docs site's reference: [docs/theming.html](../theming.html). The parts that
matter for the code:

- base.css declares no public color but `--glow` and `--drop-shadow`: on each context root it
  computes a private `--_*` with the public name as its fallback, and the rules read only `--_*`,
  so a seed overridden on a bar or dropdown re-derives every color inside it. `--_*` is internal:
  themes and user CSS set the public names, never read `--_*`.
- The common props are classes painted by one rule each in base.css; a theme changes them with
  variables, never a selector. `tone` sets `--tone` and `--on-tone`, inherited so the nearest
  `.tone-*` wins. `selected` is the one current-item state, the built-ins all use it.
- The classes users may target are the stable ones
  ([#269](https://github.com/ankurs47/lunebar/issues/269)); anything else in the node tree may
  change. A part class is scoped by its component (`.item .title` vs `.header .title`).
- `lunebar init` writes a matugen template (`matugen/colors.css`) producing `colors.css` for
  `style.css` to import; it sets the public names from Material roles (each tone with its `--on-*`
  text color) and leaves `--success` and
  `--warning` to the theme. Lunebar reads `@import` lines itself to watch imported files, so a
  matugen rewrite restyles at once.
- Fixed sizes and type in base.css are variables with the old value as fallback, and parts read
  the shared tokens (`--weight-strong`, `--font-sm`, `--caption-*`, `--hover-bg`) rather than
  literals: so `--header-margin`, `--level-percent-width`, `--graph-width`/`--graph-height`,
  `--strip-item-gap` (apart from `--strip-gap`, between buttons), `--button-gap`, `--counter-gap` and
  `--tooltip-border`. Tooltips sit outside `window.bar`, so they set `--font-family` and
  `--font-size` themselves. A message's accent border shows only when it is toned.
- A unit test (`cargo test --lib styles`, run in headless Sway by CI) parses base.css, every
  built-in theme, `data/init/style.css` and the rendered matugen template, and fails on any
  parse error.
- Light and dark: Lunebar sets each provider's `prefers-color-scheme` from
  `gtk-interface-color-scheme` and updates it on change.
