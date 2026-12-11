# Config

## Decisions

- JavaScript is the only config language: `~/.config/lunebar/init.js`, an ES module whose default
  export (or a Promise of one) is the config. It may import any module in the config folder.
  TOML, KDL, YAML and JSON were rejected: they can't hold custom widgets without a second language.
- Styling is CSS files ([theming.md](theming.md)).
- `bars` is an object keyed by bar name, so overrides can change one bar.
- Global settings sit at the top level; there is no `settings` key.
- No global widget-defaults table: a shared setting is a variable or module.
- Unknown keys and options are errors, with `file:line:col` and a suggestion.
- `bar.merge` merges plain objects recursively; everything else replaces; `null` removes.
- Configs are JavaScript, not TypeScript; type checking comes from generated `.d.ts` files.

## Example

```js
import { w, poll, http, secret, icon } from 'lunebar';

// Top-level signals are shared by every bar; a poll runs only while something reads it.
const notifs = poll('2m', function* () {
    const token = yield secret('gh_token');
    return yield http.json('https://api.github.com/notifications',
        { headers: { Authorization: `Bearer ${token}` } });
}, { init: [] });
// Shape once; rows only bind fields.
const items = notifs.map(list => list.map(n => ({ id: n.id, title: n.subject.title, url: n.subject.url })));

const github = w.button([w.icon(icon.github), items.map(n => n.length || '')], {
    name: 'github',
    status: notifs,
    class: { alert: () => items.get().length > 0 },
    // A command closes the dropdown it's in.
    dropdown: () => w.column(w.each(items, n =>
        w.button(w.label(n.title, { max_chars: 60 }), { on_click: ['xdg-open', n.url] }))),
});

const left = [w.workspaces(), w.focused_window({ max_chars: 50 })];
const status = w.group([w.volume(), w.network()]);

/** @type {import('lunebar').Config} */
export default {
    bars: {
        main: {
            output: { model: /U2723QE/ },  // survives connector changes from docks
            left,
            center: [w.clock()],
            right: [github, w.tray(), status],
            collapse: ['github'],
        },
        laptop: { output: 'eDP-1', left, right: [status, w.battery()] },
    },
    theme: 'nord',
    services: { audio: { max_volume: 150 } },
};
```

## Top-level keys

| Key | Default | Meaning |
| --- | --- | --- |
| `bars` | `bar.default_config.bars` | Bars by name (below) |
| `theme` | `'default'` | Theme name, or a signal of one ([theming.md](theming.md#themes)) |
| `base_style` | `true` | `false` drops the base stylesheet; the palette stays |
| `icons` | `{}` | `{ style, names, apps }` ([icons.md](icons.md#overrides-and-styles)) |
| `icon_theme` | system's | Icon theme for theme names and app icons |
| `services` | `{}` | Options per service ([services.md](services.md#options)) |
| `log_level` | `'info'` | A level or `{ '*': 'info', weather: 'debug' }` ([diagnostics.md](diagnostics.md#the-log)) |
| `notify_errors` | `true` | Desktop notification when an edit fails to load |

## Bars

| Key | Default | Meaning |
| --- | --- | --- |
| `output` | `'*'` | Which outputs get this bar (below) |
| `position` | `'top'` | `'top'` or `'bottom'`; vertical bars later |
| `height` | content's | Pixels; unset, CSS decides |
| `layer` | `'top'` | `'background'`, `'bottom'`, `'top'`, `'overlay'` |
| `exclusive` | `true` | Reserve space; `false` floats over windows |
| `margin` | `0` | Number or `{ top, right, bottom, left }`; an exclusive bar reserves its vertical margins |
| `namespace` | `'lunebar'` | Layer-shell namespace for compositor rules |
| `class` | none | Extra window classes: string, list, or a signal of either |
| `hide_on_fullscreen` | `false` | Needs `caps.fullscreen` (#52) |
| `blur` | `false` | Blur behind the bar and `.blur` on it; needs `caps.blur` |
| `errors` | `true` | Add `w.errors` at the end of `right` unless placed |
| `left`, `center`, `right` | `[]` | Section children |
| `collapse` | `[]` | Widget names to hide, in order, when sides would overlap the centre |

The bar's name is a class on its window (`window.bar.main`). Everything else about looks is CSS.

### Matching outputs

An output gets every bar whose `output` matches; bars follow hotplug.

| `output` | Matches |
| --- | --- |
| `'*'`, `'DP-1'`, `'DP-*'` | Connector name, `*` wildcard |
| `{ make, model, description, connector }` | Every given field; string (exact) or RegExp |
| `out => boolean` | A predicate over those fields |
| `[m1, m2]` | Any of them |

`lunebar msg outputs` lists the fields. A config whose bars match no output logs a warning.

### Sections, groups, collapse

Sections are laid out by a `GtkCenterBox`, so the centre stays centred. A child is anything a
container accepts ([api.md](api.md#widget-syntax)), including a function called per bar:
`({ output }) => output.connector === 'eDP-1' ? w.battery() : null`.

`w.group([...])` is a row with the `group` class that hides while none of its children is visible.

`collapse` hides the named widgets in order, by natural width, until the sides fit, and shows them
again when there's room.

## Built-in widget options

Every built-in works with no options and takes one options object, which also accepts the common
props. `name` tells two instances apart for `collapse`, IPC and CSS; `source` swaps in another
service. `bar.default_config` (planned, #28) is the fallback config and a starting point:
`bar.merge(bar.default_config, { bars: { main: { position: 'bottom' } } })`.

## Splitting files and per-host overrides

Relative imports work; every loaded file is watched. CSS splits with `@import`. `merge` is
planned, not exported yet (#201).

```js
// init.js
import { hostname, merge, try_import } from 'lunebar';
import bars from './bars.js';
const host = await try_import(`hosts/${hostname}.js`);   // null if missing
export default merge({ bars, theme: 'nord' }, host?.default);
```

`bar.merge(...configs)` returns a new object: arguments apply left to right, `null`/`undefined`
are skipped, plain objects merge recursively, a key set to `null` removes it (so `laptop: null`
drops a bar), and arrays, widgets, functions, signals and RegExps replace.

`bar.try_import(path)` resolves against the config folder, returns `null` only when the file
doesn't exist, and rethrows anything else. Files it loads are watched.

## Validation and `lunebar check`

The config is validated before any bar is built, and each widget's options when it's created:

```
init.js:31:5: bars.main.positon: unknown key (did you mean 'position'?)
bars.js:8:12: bars.laptop.height: expected a number of pixels, got the string "32px"
```

Reactive values are checked when they produce a value. At startup an invalid config falls back to
the default; on an edit the running bar stays.

`lunebar check [dir]` loads the config as a reload would, without bars, prints
`file:line:col: message` lines and exits 0 when it loads.

## Editor support

- `types/lunebar.d.ts` is generated so it can't drift (#95): `tsc` emits the JS layer's
  declarations from its JSDoc and `rollup-plugin-dts` bundles them into one file, holding only
  `index.js`'s exports and the types they reach (`tools/types/generate.sh`). Members tagged
  `@internal` are stripped. Checked in; a pre-commit hook regenerates it, so CI fails when stale;
  embedded in the binary for `lunebar init`.
- Widget functions are typed from the checks that check their arguments (`Check<T>`,
  widgets.md, "Defining widgets"), so their types can't drift from what they accept.
- The services' types are the typedefs in `svc.js`, written by hand rather than generated from the
  field tables: generating them would mean declaring every value's type in Rust as well. A Rust test
  per service (`src/testing/typedefs.rs`) holds their names to the table and to the items the
  service publishes; their value types are kept by review.
- The default config, the starter `init.js` and `tests/types/` are checked against that file
  alone, with the settings `lunebar init` writes (`tools/types/jsconfig.json`, not strict; a test
  holds the starter `jsconfig.json` to it but for `paths`).
- `lunebar init [dir]` writes the starter files in `data/init/`: `init.js`, `style.css`,
  `jsconfig.json` (`checkJs`, `paths` for `lunebar`, no DOM lib) and a matugen template
  (theming.md), keeping any that exist, and always rewrites `types/` (`lunebar.d.ts`,
  `globals.d.ts`). `--types` writes only `types/`, as after an upgrade. A test runs `lunebar
  check` on what it writes.
- The config is typed with `/** @type {import('lunebar').Config} */` (`ConfigOverride` for host
  files), a comment rather than a helper function.
