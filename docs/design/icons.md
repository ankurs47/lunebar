# Icons

**Decision: Lunebar embeds its own symbolic SVG icons, so a fresh install draws every built-in
widget without depending on an icon theme or font being installed.** Config code names them through
`bar.icon` (`bar.icon.cpu`, `bar.icon.github`). Nerd Font glyphs are an opt-in style, used only when
a font that covers them is installed. App icons (taskbar, tray, media players) still come from the
system, since only the system knows the installed apps.

## The embedded set

- **Source:** [Pictogrammers Material Design Icons](https://pictogrammers.com/library/mdi/)
  (Apache-2.0), plus a few [Octicons](https://github.com/primer/octicons) (MIT) where GitHub's own
  artwork is wanted (`github`, `cpu`). MDI is the same artwork as Nerd Fonts' `nf-md-` glyphs, so
  the SVG and glyph styles look alike, and it covers what a bar needs: battery and Wi-Fi levels,
  volume, Bluetooth, media, power, brightness, weather.
- **Only what's named is embedded:** the curated vocabulary below, a few dozen icons and tens of
  kilobytes, not MDI's ~7,000. Adding a name is a pull request.
- **Filled icons only.** GTK recolours a symbolic SVG through its fill, so the icon follows CSS
  `color` like text. Stroked sets (Lucide, most of Tabler) don't recolour cleanly without converting
  strokes to paths.
- **Stored** as `lunebar-<name>-symbolic.svg` in a GResource, registered with
  `Gtk.IconTheme.add_resource_path()`. The `lunebar-` prefix keeps them from colliding with theme
  icons.
- **Licences:** the Apache-2.0 and MIT texts, any upstream NOTICE, and a credits file listing each
  icon's source ship with Lunebar. Before vendoring, each set's LICENSE is checked again. Adwaita's
  icons are not vendored (CC BY-SA or LGPL); they're used only through the system theme.

## `bar.icon`

`bar.icon` is a frozen object of named icons. Each value is an icon reference, accepted anywhere an
icon is (`w.icon(bar.icon.cpu)`, `w.button(w.icon(bar.icon.github), { on_click })`, a built-in's `icon` option).
A reference is resolved when the widget is built, so config overrides apply wherever the reference
was taken.

- **Names are `snake_case` and describe meaning, not artwork:** `cpu`, `memory`, `temperature`,
  `volume_high`, `volume_muted`, `wifi_strength_3`, `battery_charging_60`, `bell`, `bell_off`,
  `github`. The full list is generated into `lunebar.d.ts`, so editors complete it. Built-in widgets
  use only these names, which makes the vocabulary their exact set of icons; [builtins.md](builtins.md) lists the names each widget adds, and grows it with
  each widget.
- **Levels** have helpers that pick the step: `bar.icon.battery(percent, { charging })`,
  `bar.icon.volume(level, muted)`, `bar.icon.wifi(strength)`, `bar.icon.brightness(level)`. Each
  returns a reference, so `w.icon(() => bar.icon.volume(svc.audio.volume.get(), svc.audio.muted.get()))`
  works. Mapping a level to an icon is presentation, so it's here, not in the services.
- **An unknown name is an error** with a suggestion (`bar.icon.cpuu: unknown icon (did you mean
  'cpu'?)`), not `undefined` and a missing icon later.

## Overrides and styles

The config's `icons` key ([config.md](config.md#top-level-keys)) controls all three kinds of icon:

```js
icons: {
    style: 'glyph',                         // built-in names use Nerd Font glyphs where the font has them
    names: {
        github: { glyph: 0xF02A4 },         // this one as a glyph whatever the style
        cpu: 'my-cpu-symbolic',             // from the icon theme or the config's icons/ folder
        printer: 'printer-symbolic',        // a new name: bar.icon.printer
    },
    apps: { 'org.wezfurlong.wezterm': 'utilities-terminal' },  // or app_id => name | null
},
```

| Key | Default | Meaning |
| --- | --- | --- |
| `style` | `'svg'` | `'svg'`: the embedded icons. `'glyph'`: each name's Nerd Font glyph (codepoints from Nerd Fonts' `glyphnames.json` at build time), falling back to the SVG where no installed font covers it |
| `names` | `{}` | Per name: a theme icon name, `{ glyph, fallback }`, or a file path. New names extend `bar.icon` (not in the generated types) |
| `apps` | `{}` | App icon overrides: an object from `app_id` (case-insensitive) to an icon name, or a function `app_id => name` returning `null` to fall through to the normal lookup |

`~/.config/lunebar/icons/` is added to the icon theme's search path ahead of everything else. An SVG
dropped there named `lunebar-cpu-symbolic.svg` replaces the embedded `cpu` without any config; one
named after a theme icon (`firefox.svg`) replaces that.

## Resolving

| Icon | Lookup, first found wins |
| --- | --- |
| `bar.icon.<name>` | `icons.names` override → the glyph, if `style: 'glyph'` and a font covers it → `lunebar-<name>-symbolic` (the config's `icons/` folder, then the embedded set) |
| A theme name (`w.icon('printer-symbolic')`) | The config's `icons/` folder → the icon theme (`icon_theme`, else the system's) → the embedded set → `fallback` → `image-missing` |
| An app (`w.icon(bar.icon.app(app_id))`) | `icons.apps` → `.desktop` lookup: exact id, case-insensitive, `StartupWMClass`, reverse-DNS tail; every `XDG_DATA_DIRS` including Flatpak's; cached → `bar.icon.app_generic` |
| A glyph (`w.icon(bar.icon.glyph(codepoint, fallback))`) | The glyph, if a font covers the codepoint → `fallback` |

Named icons deliberately skip the system theme, so the bar looks the same on every machine; a user
who wants their theme's look points `icons.names` at theme names. A glyph renders as a label (with
the `glyph` class, so CSS sets its font and size) and is checked once with Pango's coverage, so a
missing Nerd Font shows the fallback instead of a box. That is logged once, naming the font to
install, and `lunebar check` reports it too. The Symbols Nerd Font is a recommended package,
never required.
