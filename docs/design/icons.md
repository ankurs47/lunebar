# Icons

## Decisions

- **Lunebar embeds its own symbolic SVG icons,** so every built-in draws without an icon theme or
  font installed. Config code names them through `bar.icon`.
- **Sources:** Pictogrammers MDI (Apache-2.0), a few Octicons (MIT), and a few drawn for Lunebar
  (`tools/icons/lunebar/`). Filled icons only, so GTK recolors them with CSS `color`.
- **Only named icons are embedded** (`tools/icons/sources.txt`, about 120). Adding one is a
  line there plus `tools/icons/vendor.sh`; builds need no network.
- **Nerd Font glyphs are an opt-in style,** used only where an installed Nerd Font covers them.
- **App icons come from the system** (desktop entries and the icon theme).
- Named icons skip the system theme, so the bar looks the same everywhere.

The installed-apps index is read on the pool and again after GIO's `AppInfoMonitor` reports a
change. A change during a read starts it over before any waiting lookup is answered, and the
monitor's handler is disconnected with the index. A glyph keeps its shaped layout for the box it
was last drawn in.

## The rest

The embedded set, `bar.icon`, overrides and resolution are the docs site's reference:
[docs/icons.html](../icons.html).
