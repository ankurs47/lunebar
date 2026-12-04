# Config

Decision: **JavaScript as the only config language**, run by QuickJS-ng, with
`~/.config/lunebar/init.js` (an ES module) as the entry point, plus **CSS files** for styling.
`init.js` exports the config and can `import` any other module in the config folder, so a config
can be one file or many. Object literals read as declaratively as TOML for simple settings, and the
same language holds custom widgets, custom services and per-monitor logic
([language.md](language.md)). The bar reloads the config in process when any loaded config file
changes; CSS reloads in place. The schema and names below were settled in #13; the JS API they use is in [api.md](api.md).

| Format | Simple settings | Nested widget trees | Logic and custom widgets | Verdict |
| --- | --- | --- | --- | --- |
| **JavaScript** | Good (object literals) | Good | Yes, in-process | **Chosen** |
| TOML | Excellent | Poor (`[[a.b.c]]` arrays) | No, needs a second language | Rejected; Ironbar ended up with TOML plus a scripting language |
| KDL | Good (familiar from Niri) | Good | No | Rejected |
| YAML | Good | Good | No | Rejected: indentation pitfalls, `no` becomes false |
| JSON | Fair | Fair | No | Rejected: no comments |

## A full example

`~/.config/lunebar/init.js` for a desktop with a laptop beside it. Built-in widget names and their
options are specified in [builtins.md](builtins.md).

```js
import { w, poll, http, secret, icon, spawn } from 'lunebar';

// A custom widget. Top-level signals are shared by every bar: one poll, whatever the outputs.
// A poll runs only while something reads it (here: the label on each bar).
// It waits twice, so it's a generator: `yield` keeps both calls owned by the poll (api.md).
const notifs = poll('2m', function* () {
    const token = yield secret('gh_token');
    const r = yield http.get('https://api.github.com/notifications',
        { headers: { Authorization: `Bearer ${token}` } });
    return r.json;
}, { init: [] });

const github = w.button([w.icon(icon.github), notifs.map(n => n.length || '')], {
    name: 'github',
    class: { alert: () => notifs.get().length > 0 },
    dropdown: dd => w.each(notifs, n =>   // built on each open, disposed on close
        w.button(w.column([                // n: the notification's fields, each a signal
            w.label(n.subject.map(s => s.title), { max_chars: 60 }),
            w.label(n.repository.map(r => r.name), { class: 'muted' }),
        ]), { on_click: () => { spawn(['xdg-open', n.url.peek()]); dd.close(); } })),
});

const left = [w.workspaces(), w.focused_window({ max_chars: 50 })];
const status = w.group([w.volume({ scroll_step: 5 }), w.network(), w.bluetooth()]);

/** @type {import('lunebar').Config} */
export default {
    bars: {
        main: {
            output: { model: /U2723QE/ },  // the desk monitor, on whatever connector the dock gives it
            left,
            center: [w.clock({ format: '%a %d %b  %H:%M' })],  // built-in dropdown: the calendar
            right: [github, w.tray(), status, w.stay_awake()],
            collapse: ['github'],          // dropped first when the sides crowd the centre
        },
        laptop: {
            output: 'eDP-1',
            left,                          // the same blueprints, built again for this bar
            center: [w.clock({ format: '%H:%M' })],
            right: [status, w.brightness(), w.battery({ dropdown: false })],
        },
    },
    theme: 'nord',                         // themes/nord/theme.css; style.css loads above it
    icons: { apps: { 'org.wezfurlong.wezterm': 'utilities-terminal' } },
    services: { audio: { max_volume: 150 } },
};
```

## Top-level keys

`init.js` exports one object as its default export, or a Promise of one (top-level `await` works).
Every key is optional; unknown keys are errors ([Validation](#validation-and-lunebar-check)).

| Key | Default | Meaning |
| --- | --- | --- |
| `bars` | `bar.default_config.bars` | Bars by name: `{ main: {...}, laptop: {...} }`. Below |
| `theme` | `'default'` | The theme's name: `themes/<name>/theme.css` in the config folder, else a built-in theme. A theme sets only what it changes over the default palette. A string, or a signal or function of one, which switches the theme in place. The config folder's `style.css`, if it exists, loads above the theme without being named. Each file, and each file it `@import`s, is watched and reloaded in place ([theming.md](theming.md#themes)) |
| `base_style` | `true` | `false` drops the shipped base stylesheet (the bar's structure and states); the palette stays |
| `icons` | `{}` | `{ style, names, apps }`: SVG or Nerd Font glyph style for named icons, overrides and additions to `bar.icon`, and app icon overrides ([icons.md](icons.md#overrides-and-styles)) |
| `icon_theme` | the system's | Icon theme for theme names and app icons; `bar.icon` names don't use it |
| `services` | `{}` | Service options by service name, applied when each service starts ([services.md](services.md#options)) |
| `log_level` | `'info'` | `'debug'`, `'info'`, `'warn'`, `'error'`, or per source: `{ '*': 'info', weather: 'debug' }`. `--log-level` and `lunebar msg log` override it ([diagnostics.md](diagnostics.md#the-log)) |
| `notify_errors` | `true` | A desktop notification when an edit fails its check ([diagnostics.md](diagnostics.md#the-error-widget)) |

Global settings sit at the top level rather than under a `settings` key: there are few, and a
nested key would only add a level to every override.

## Bars

**Decision: `bars` is an object keyed by bar name, not an array.** A per-host file or a merge can
then change one bar (`bars: { main: { position: 'bottom' } }`) without repeating the others, which
an array can't express without indices. The name is also a CSS class on the bar's window
(`window.bar.main`) and lets `lunebar msg` address one bar.

| Key | Default | Meaning |
| --- | --- | --- |
| `output` | `'*'` | Which outputs get this bar. Below |
| `position` | `'top'` | `'top'` or `'bottom'`. Vertical bars (`'left'`, `'right'`) are later: sections and built-in widgets assume a horizontal bar |
| `height` | content's | Thickness in pixels. Unset, the bar takes its content's natural height, so CSS (`min-height`, padding) decides |
| `layer` | `'top'` | Layer-shell layer: `'background'`, `'bottom'`, `'top'`, `'overlay'` |
| `exclusive` | `true` | Reserves its space so windows don't cover it; `false` floats over them |
| `margin` | `0` | Gap between the bar and the output's edges: a number, or `{ top, right, bottom, left }`. This is the layer surface's margin; CSS can't move a surface. An exclusive bar reserves both vertical margins, so windows keep the same gap from the bar (`height: 30, margin: 4` reserves 38 px) |
| `namespace` | `'lunebar'` | Layer-shell namespace, for compositor rules (`layerrule = blur, lunebar` on Hyprland) |
| `class` | none | Extra CSS classes on the bar's window, besides `bar` and its name: a string, a list, or a signal of either (a theme switcher, [theming.md](theming.md#hot-reload-and-theme-switching)) |
| `hide_on_fullscreen` | `false` | Hides the bar while a fullscreen window is on its output (#52). Needs `caps.fullscreen` |
| `blur` | `false` | Blur behind the bar (ext-background-effect) and the `.blur` class on its window. Needs `caps.blur` ([capabilities.md](capabilities.md#blur)) |
| `errors` | `true` | Adds `w.errors` at the outer end of `right` unless the layout places it; `false` leaves it off this bar ([diagnostics.md](diagnostics.md#the-error-widget)) |
| `left`, `center`, `right` | `[]` | The sections' children. Below |
| `collapse` | `[]` | Widget names to drop, first first, when the sides would overlap the centre. Below |

Everything else about looks (background, padding, spacing between widgets, corner radius) is CSS
([theming.md](theming.md)). `height` and `margin` are config because they size the layer surface
and its exclusive zone.

### Matching outputs

An output gets every bar whose `output` matches it, so a top and a bottom bar on one output are two
entries. Bars follow hotplug: each output added is matched against every bar, and an output's bars
go when it does (#21).

| `output` | Matches |
| --- | --- |
| `'*'` | Every output |
| `'DP-1'`, `'DP-*'` | The connector name, with `*` as a wildcard |
| `{ make, model, description, connector }` | Every field given matches; each value is a string (exact) or a RegExp. Connector names change with docks and port order; models don't |
| `out => boolean` | A function of `{ connector, make, model, description }` |
| `[m1, m2]` | Any of them |

`lunebar msg outputs` ([ipc.md](ipc.md)) lists the fields of each connected output. An output that no bar
matches gets no bar, and a config whose bars match no connected output logs a warning naming the
outputs it saw.

### Sections and groups

`left`, `center` and `right` hold the bar's children, laid out by a `GtkCenterBox`: the centre stays
centred on the output, whatever the sides hold. A child is anything a container accepts (see
[Widget syntax](api.md#widget-syntax)): a widget, a string, a signal, or a function called per bar
with that bar's context, so a section can differ per output without a second bar:

```js
right: [w.tray(), ({ output }) => output.connector === 'eDP-1' ? w.battery() : null],
```

A group is `w.group([...])`: a row with the `group` class, so CSS can draw one pill around several
widgets, which hides itself while none of its children is visible (a status group whose widgets all
lack a service). It is the only primitive the bar layout adds to [widgets.md](widgets.md).

`collapse` keeps a narrow output usable, as the reference bar does: when the left or right section
would overlap the centre, Lunebar hides the widgets named in `collapse`, in order, until they fit,
measured from the widgets' natural widths, and shows them again when there's room. A group whose
widgets are all hidden hides with them. A widget that shrinks instead of going (the reference
bar's Pi-hole button) is later.

## Built-in widgets: defaults and options

Each built-in widget works with no options (`w.clock()`) and takes its options as one object, which
also accepts the common props (`class`, `name`, `dropdown`, `on_click`, ...). Overriding one option
is passing that option: `w.clock({ format: '%H:%M' })` keeps every other default. Built-ins always
carry their type class (`.clock`); a `name` adds another, and tells two instances apart for
`collapse`, IPC and CSS (`w.clock({ name: 'utc_clock', timezone: 'UTC' })`). Each built-in also
takes `source`, a service to read instead of the built-in one ([services.md](services.md)).

There is no global table of widget defaults (`widgets: { clock: { format } }`). A configured widget
is a blueprint that can be placed any number of times, so a shared setting is a variable or a
module (`export const clock = w.clock({ format: '%H:%M' })`), which keeps each option in one place
and visible where it's used.

`bar.default_config` is the built-in default config (workspaces, clock, tray, the status
widgets), the one used when the user's config fails to load. A config can start from it:
`export default bar.merge(bar.default_config, { bars: { main: { position: 'bottom' } } })`.

## Splitting the config into files

Modules in the config folder import each other with relative paths
(`import github from './widgets/github.js'`). The bar watches every file that was loaded, not just
`init.js`. CSS splits the same way with `@import`.

```
~/.config/lunebar/
├── init.js             // entry point: export default { bars, theme }
├── bars.js             // layouts
├── widgets/
│   ├── github.js       // one custom widget per file
│   └── home-assistant.js
├── services/
│   └── home-assistant.js  // custom services
├── hosts/
│   └── laptop.js       // per-machine overrides
├── jsconfig.json       // written by lunebar init: editor type checking
├── types/              // written by lunebar init: lunebar.d.ts
├── icons/              // SVGs that override or add icons (icons.md)
├── themes/
│   └── nord/
│       ├── theme.css   // @import "widgets.css"; :root { --accent: #88c0d0; ... }
│       └── widgets.css
└── style.css           // personal tweaks over the theme; @import "colors.css" from matugen
```

```js
// widgets/github.js
import { w } from 'lunebar';
export default w.button(/* ... */, { name: 'github' });
```

## Per-host overrides and `bar.merge`

One config folder can serve several machines (a dotfiles repo): the base config is shared, and a
per-host module changes what differs.

```js
// init.js
import { hostname, merge, try_import } from 'lunebar';
import bars from './bars.js';

const host = await try_import(`hosts/${hostname}.js`);  // null if the file doesn't exist

export default merge({ bars, theme: 'nord' }, host?.default);
```

```js
// hosts/laptop.js: one bar on whatever output there is, at the bottom, with a shorter right side
import { w } from 'lunebar';
import { status } from '../bars.js';

/** @type {import('lunebar').ConfigOverride} */
export default {
    bars: {
        main: { output: '*', position: 'bottom', right: [w.tray(), status, w.battery()] },
        laptop: null,
    },
    services: { brightness: { ddc: false } },
};
```

`bar.merge(...configs)` returns a new object and changes none of its arguments:

- Arguments are applied left to right; `undefined` and `null` arguments are skipped, so an absent
  host file costs nothing.
- Plain objects (object literals) merge key by key, recursively.
- A key set to `null` removes that key, so the default applies again (`laptop: null` above drops
  that bar).
- Everything else replaces: arrays, widgets, functions, signals, RegExps. Arrays are not
  concatenated: whether a host wants to add, remove or reorder a section's widgets can't be guessed,
  so it writes the section out, usually from widgets the shared module exports.

`bar.try_import(path)` resolves `path` against the config folder (not the calling file, which a
library function can't see), returns `null` only when the file doesn't exist, and rethrows any
other error, so a syntax error in a host file is reported rather than silently skipped. Files loaded
through it are watched like any import. `bar.hostname` is the machine's host name.

## Validation and `lunebar check`

The exported config is validated before any bar is built, and each widget's options when it's
created. Errors name the file, line and column of the user's code (each blueprint records where it
was created), the path into the config, and a suggestion where one is likely:

```
init.js:31:5: bars.main.positon: unknown key (did you mean 'position'?)
init.js:24:18: bars.main.right[2]: w.button: 'lable' is not an option (did you mean 'label'?)
bars.js:8:12: bars.laptop.height: expected a number of pixels, got the string "32px"
init.js:12:3: bars.main.output: { modle } is not a match field (connector, make, model, description)
```

- Unknown keys and options are errors, not warnings: a misspelt option would otherwise do nothing,
  silently. Custom widgets are the user's own functions, so only the primitives they return are
  checked.
- Values are checked for type and range (`position` is one of its values, `height` a positive
  number). Values given as signals or functions are checked when they first produce a value, at
  runtime, and reported the same way.
- At startup, an invalid config falls back to `bar.default_config` and shows the errors in the
  `w.errors` widget; on an edit, the running bar stays ([architecture.md](architecture.md)).

`lunebar check [dir]` loads a config exactly as a reload would, without showing bars: it runs
`init.js` (with a 10 s limit on its top-level `await`s), validates the config and
every blueprint, and prints errors as `file:line:col: message`, one per line, for editors and
scripts; the exit status is 0 when the config loads. Services start lazily, so checking a config
doesn't connect to daemons unless its top-level code reads them. On an edit the bar does the same
in a new runtime, and swaps to it only if it loads ([architecture.md](architecture.md#reload-and-errors)).

## JavaScript, not TypeScript; editor support

**Decision: configs are JavaScript, with type checking from generated definitions; no TypeScript
in v1.** QuickJS-ng runs JavaScript only. TypeScript would need a strip or bundle step inside the
bar, which moves error line numbers (or needs source maps) and adds a compiler to the runtime, for
what `checkJs` with good definitions already gives in an editor.

- **Definitions.** `lunebar.d.ts` has two parts, generated so they can't drift from the code (#95).
  The JS layer is written in JavaScript with JSDoc types, and `tsc --allowJs --declaration` emits
  its part. The services (fields, items, methods, events) are generated from their field tables
  ([architecture.md](architecture.md#service-base)) as the signal-shaped objects config code sees
  (a read-only field becomes a read-only signal, a writable one a writable signal, an operation a
  Promise). Both are generated at build time and checked in, and CI fails if they're stale, so
  building Lunebar doesn't need Node. The definitions are embedded in the binary.
- **`lunebar init`** (#59) writes a starter `init.js` and `style.css`, `jsconfig.json`
  (`checkJs`, and `paths` mapping `lunebar` to `types/lunebar.d.ts`) and `types/`. `lunebar init
  --types` rewrites only `types/`, after an upgrade; `lunebar check` warns when `types/` is from
  another version.
- **`// @ts-check`** in a file, or `checkJs` in `jsconfig.json`, gives completion and type errors in
  any editor with a TypeScript language server (Neovim with `ts_ls` or `vtsls`, VS Code, Helix,
  Zed); Lunebar itself never runs TypeScript. `jsconfig.json` leaves the DOM out of `lib`, since the
  bar has no `document` or `fetch`.
- **The exported config is typed with a JSDoc line**, which `lunebar init` writes above the export:
  `/** @type {import('lunebar').Config} */`. Without it `export default { ... }` is an untyped
  object, and `bars`, `position` or a misspelt key get no completion or checking. A comment rather
  than a `bar.config({...})` helper, so the API gains no name for it. `bar.merge` already returns a
  `Config`, and a per-host file uses `/** @type {import('lunebar').ConfigOverride} */`, the same
  shape with every key optional and `null` allowed.
