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

## The rest

Top-level keys, bars, output matching, sections, per-host overrides and validation are the docs
site's reference: [docs/config.html](../config.html). The editor-support pipeline is internal:

- `types/lunebar.d.ts` is generated so it can't drift: `tsc` emits the JS layer's declarations from
  its JSDoc and `rollup-plugin-dts` bundles them into one file, holding only `index.js`'s exports
  and the types they reach (`tools/types/generate.sh`). Members tagged `@internal` are stripped.
  Checked in; a pre-commit hook regenerates it, so CI fails when stale; embedded in the binary for
  `lunebar init`.
- Widget functions are typed from the checks that check their arguments (`Check<T>`,
  widgets.md), so their types can't drift from what they accept.
- The built-in Rust services' types are generated from `contract/services.json` into
  `js/lunebar/generated/service_types.d.ts` (`tools/schema/services.py`, re-exported by
  `js/lunebar/services/svc.js`), along with the runtime tables
  (`js/lunebar/generated/service_tables.js`). A Rust test per service
  (`src/testing/schema.rs`) checks that every field the service publishes — top-level, list items
  and live records — matches its schema.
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
