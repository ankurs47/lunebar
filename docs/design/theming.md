# Theming

Styling is plain GTK CSS, hot-reloaded on save, with palettes as `@define-color` files so matugen or pywal can generate them.

**Conventions**

- Every widget gets a type class (`.module`, `.volume`, `.github`) and an optional `id`
- State is expressed as classes the widget sets: `.alert`, `.muted`, `.active`, `.charging`, `.empty`
- Dropdowns are `popover.dropdown` with the module's class, so each can be styled separately; the
  widget that opened one has `.open` while it's open
- A shipped base stylesheet defines the palette names (`@surface`, `@primary`, `@warning` …); user CSS overrides it
- Theme switching at runtime = swap the palette file; no restart

Example `style.css`:

```css
@import url("colors.css");   /* @define-color primary …, from matugen */

.bar                       { background: alpha(@surface, 0.85); border-radius: 12px; }
.module:hover              { background: alpha(@primary, 0.12); transition: 150ms; }
.module.github.alert       { color: @warning; }
popover.dropdown           { background: @surface; border-radius: 16px; padding: 12px; }
.volume slider highlight   { background: @primary; }
```

Limits to document: no flexbox or grid, no `:has()`, and GTK's own property names (e.g. `-gtk-icon-size`).

## Layout lives in the config; looks live in CSS

GTK CSS styles widgets but can't arrange them. It has no `display: flex`, `grid`, `order` or `position`; placement comes from GTK container widgets, which `init.lua` creates.

| `init.lua` (layout) | `style.css` (looks) |
| --- | --- |
| Which modules exist, and in which section (left, center, right) | Bar background, transparency, corner radius |
| Their order, and which ones are grouped together | Spacing, padding, sizes |
| A row or a column (e.g. two-line stats) | Colors per state (`.battery.charging`, `.github.alert`) |
| What a dropdown contains, and in what arrangement | Dropdown card style, hover effects, transitions |
| Per-monitor differences | Fonts and icon sizes |

Moving the clock from center to right is a config edit:

```lua
center = { },
right  = { w.clock {}, w.tray {} },
```

Making it bold and accent-colored, with a pill on hover, is pure CSS:

```css
.clock        { font-weight: bold; color: @primary; }
.clock:hover  { background: alpha(@primary, 0.15); border-radius: 999px; }
```

Consequence: a shared theme (a CSS file) can restyle a bar completely but can't rearrange it; sharing a layout means sharing config. If themes should also change layout, a theme would need a Lua layout section. Only web technology has CSS that does layout, at a much higher memory cost.
