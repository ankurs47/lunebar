# Icons

**Decision: Lunebar embeds its own symbolic SVG icons, so a fresh install draws every built-in
widget without depending on an icon theme or font being installed.** Config code names them through
`bar.icon` (`bar.icon.cpu`, `bar.icon.github`). Nerd Font glyphs are an opt-in style, used only when
a font that covers them is installed. App icons (taskbar, tray, media players) still come from the
system, since only the system knows the installed apps.

## The embedded set

- **Source:** [Pictogrammers Material Design Icons](https://pictogrammers.com/library/mdi/)
  (Apache-2.0), plus a few [Octicons](https://github.com/primer/octicons) (MIT) where GitHub's own
  artwork is wanted (`github`, `cpu`), and a few drawn for Lunebar (`tools/icons/lunebar/`, MIT)
  where neither set has the icon: `ethernet` and `ethernet_lock`, a port outline after the
  wired icons of Papirus and Tela, the lock the same as the Wi-Fi ones (`wifi_strength_N_lock`).
  Their glyph is a stand-in MDI icon's, named in `sources.txt`. MDI is the same artwork as Nerd Fonts' `nf-md-` glyphs, so
  the SVG and glyph styles look alike, and it covers what a bar needs: battery and Wi-Fi levels,
  volume, Bluetooth, media, power, brightness, weather.
- **Only what's named is embedded:** the vocabulary in `tools/icons/sources.txt` (each name and the
  icon it comes from), under a hundred icons and tens of kilobytes, not MDI's ~7,000. Adding a name
  is a pull request: a line there, then `tools/icons/vendor.sh`, which copies the SVGs into
  `data/icons/` and writes each name's Nerd Font codepoint to `js/lunebar/icons/codepoints.js`
  (MDI's own codepoints are Nerd Fonts' `nf-md-` ones; Octicons' come from Nerd Fonts'
  `glyphnames.json`). Builds need no network.
- **Filled icons only.** GTK recolours a symbolic SVG through its fill, so the icon follows CSS
  `color` like text. Stroked sets (Lucide, most of Tabler) don't recolour cleanly without converting
  strokes to paths.
- **Stored** as `lunebar-<name>-symbolic.svg` in a GResource that `build.rs` compiles, registered
  with `Gtk.IconTheme.add_resource_path()`. They sit at the resource path's root, where GTK treats
  them as unthemed: no theme can shadow them, and the `lunebar-` prefix keeps them from colliding
  with theme icons.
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
  `github`. The full list is the type of `bar.icon` (from `codepoints.js`), so editors complete
  it, and goes into `lunebar.d.ts` with #95. Built-in widgets
  use only these names, which makes the vocabulary their exact set of icons; [builtins.md](builtins.md) lists the names each widget adds, and grows it with
  each widget.
- **Levels** have helpers that pick the step: `bar.icon.battery(percent, { charging })`,
  `bar.icon.volume(level, muted)`, `bar.icon.wifi(strength, { lock })` (`lock`: the same bars with
  a lock drawn in, for a VPN), `bar.icon.brightness(level)`. Each
  returns a reference, so `w.icon(() => bar.icon.volume(svc.audio.volume.get(), svc.audio.muted.get()))`
  works. Mapping a level to an icon is presentation, so it's here, not in the services.
- **An unknown name is an error** with a suggestion (`bar.icon.cpuu: unknown icon (did you mean
  'cpu'?)`), not `undefined` and a missing icon. It's raised when a widget shows the reference,
  reported at the widget's call site: `icons.names` can add names, and the config's `icons` is read
  only after `init.js` has run, so reading `bar.icon.printer` there can't be judged yet.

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
| `style` | `'svg'` | `'svg'`: the embedded icons. `'glyph'`: each name's Nerd Font glyph (codepoints recorded when the set is vendored), falling back to the SVG where no installed Nerd Font has it |
| `names` | `{}` | Per name: a theme icon name, `{ glyph, fallback }`, or a file path. New names extend `bar.icon` (not in the generated types) |
| `apps` | `{}` | App icon overrides: an object from `app_id` (case-insensitive) to an icon name, or a function `app_id => name` returning `null` to fall through to the normal lookup |

`~/.config/lunebar/icons/` comes ahead of everything else: before asking the icon theme for a
name, Lunebar looks there for `<name>.svg` or `<name>.png` (once per name and config load). An SVG
dropped there named `lunebar-cpu-symbolic.svg` replaces the embedded `cpu` without any config; one
named after a theme icon (`firefox.svg`) replaces that, app icons included. (Adding the folder to
GTK's search path wouldn't do: a loose file there is only a fallback behind the theme.)

## Resolving

| Icon | Lookup, first found wins |
| --- | --- |
| `bar.icon.<name>` | `icons.names` override → the glyph, if `style: 'glyph'` and a font covers it → `lunebar-<name>-symbolic` (the config's `icons/` folder, then the embedded set) |
| A theme name (`w.icon('printer-symbolic')`) | The config's `icons/` folder → the icon theme (`icon_theme`, else the system's) → the embedded set → `fallback` → `image-missing` |
| An app (`w.icon(bar.icon.app(app_id))`) | `icons.apps` → `.desktop` lookup: exact id, case-insensitive, `StartupWMClass`, reverse-DNS tail → the entry's `Icon` (a path that's gone counts as none) → an icon named after the `app_id` → `bar.icon.app_generic` |
| A glyph (`w.icon(bar.icon.glyph(codepoint, fallback))`) | The glyph, if the Nerd Font has the codepoint → `fallback` (a reference or theme name; none by default). An `icons.names` glyph without a `fallback` falls back to the name's SVG |

The desktop entries are GIO's (`g_app_info_get_all`, so every `XDG_DATA_DIRS` including Flatpak's
exports, hidden ones left out), read on the pool at the first lookup and again after GIO reports a
change; one index per process, shared across reloads. Until the first read finishes, an app shows
the generic icon. `bar.apps.lookup` ([api.md](api.md)) uses the same index and matching.

Named icons deliberately skip the system theme, so the bar looks the same on every machine; a user
who wants their theme's look points `icons.names` at theme names.

**Glyphs** draw in the same `GtkImage` as any icon, as a symbolic paintable, so `-gtk-icon-size`
sizes them and CSS `color` colours them like the SVGs. They come from one installed Nerd Font
family, chosen once: Symbols Nerd Font, else a `* Nerd Font Mono` (one width), else any
`* Nerd Font`. Never from Pango's fallback: other fonts put their own characters at the same
private-use codepoints (DejaVu Sans has one at U+F408, the Octicons GitHub mark). Coverage is
checked once per codepoint in that family, so a missing glyph shows the fallback instead of a box
or a stranger's character. No Nerd Font installed is logged once, naming the font to install, and
`lunebar check` reports it too. The Symbols Nerd Font is a recommended package, never required.
