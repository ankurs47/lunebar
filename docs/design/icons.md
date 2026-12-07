# Icons

## Decisions

- **Lunebar embeds its own symbolic SVG icons,** so every built-in draws without an icon theme or
  font installed. Config code names them through `bar.icon`.
- **Sources:** Pictogrammers MDI (Apache-2.0), a few Octicons (MIT), and a few drawn for Lunebar
  (`tools/icons/lunebar/`). Filled icons only, so GTK recolours them with CSS `color`.
- **Only named icons are embedded** (`tools/icons/sources.txt`, under a hundred). Adding one is a
  line there plus `tools/icons/vendor.sh`; builds need no network.
- **Nerd Font glyphs are an opt-in style,** used only where an installed Nerd Font covers them.
- **App icons come from the system** (desktop entries and the icon theme).
- Named icons skip the system theme, so the bar looks the same everywhere.

## The embedded set

`vendor.sh` copies SVGs into `data/icons/` as `lunebar-<name>-symbolic.svg` and writes each name's
Nerd Font codepoint to `js/lunebar/icons/codepoints.js`. `build.rs` compiles them into a GResource
registered with `IconTheme.add_resource_path()`, at the root so no theme shadows them. Licences,
NOTICEs and a credits file ship with them. Adwaita icons are not vendored.

## `bar.icon`

A frozen object of icon references, accepted wherever an icon is. References resolve when a widget
is built, so config overrides apply everywhere.

- Names are `snake_case` and describe meaning: `cpu`, `volume_muted`, `wifi_strength_3`,
  `battery_charging_60`, `github`. The list types `bar.icon`, so editors complete it.
- Level helpers return references: `bar.icon.battery(percent, { charging })`,
  `bar.icon.volume(level, muted)`, `bar.icon.wifi(strength, { lock })`,
  `bar.icon.brightness(level)`.
- An unknown name is an error with a suggestion, raised when a widget shows it (config `icons.names`
  may add names after `init.js` runs).

## Overrides and styles

```js
icons: {
    style: 'glyph',                        // Nerd Font glyphs where a font has them
    names: {
        github: { glyph: 0xF02A4 },        // glyph whatever the style
        cpu: 'my-cpu-symbolic',            // theme name or config icons/ file
        printer: 'printer-symbolic',       // a new name
    },
    apps: { 'org.wezfurlong.wezterm': 'utilities-terminal' },   // or app_id => name | null
},
```

`~/.config/lunebar/icons/` comes first for any name: `lunebar-cpu-symbolic.svg` replaces the
embedded `cpu`, `firefox.svg` replaces the theme's Firefox icon.

## Resolving

| Icon | Lookup, first found wins |
| --- | --- |
| `bar.icon.<name>` | `icons.names` → glyph (style `'glyph'`, font covers it) → `lunebar-<name>-symbolic` (config `icons/`, then embedded) |
| Theme name | config `icons/` → icon theme → embedded set → `fallback` → `image-missing` |
| `bar.icon.app(app_id)` | `icons.apps` → desktop entry (exact id, case-insensitive, `StartupWMClass`, reverse-DNS tail) → its `Icon` → an icon named `app_id` → `app_generic` |
| `bar.icon.glyph(cp, fallback)` | The glyph if the font has it → `fallback` |

Desktop entries come from GIO (all `XDG_DATA_DIRS`, Flatpak included), read on the pool at first
lookup and again on change; one index per process, shared with `bar.apps.lookup`.

**Glyphs** draw as symbolic paintables in the same `GtkImage`, sized by `-gtk-icon-size`. One Nerd
Font family is chosen once (Symbols Nerd Font, else a `* Nerd Font Mono`, else any), never Pango's
fallback (other fonts use the same private-use codepoints). Coverage is checked per codepoint. No
Nerd Font is logged once.
