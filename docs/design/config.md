# Config format

Decision: **JavaScript as the only config language**, run by GJS, with
`~/.config/lunebar/init.js` (an ES module) as the entry point, plus **CSS files** for styling.
`init.js` exports the config and can `import` any other module in the config folder, so a config
can be one file or many. Object literals read as declaratively as TOML for simple settings, and the
same language holds custom widgets, custom services and per-monitor logic
([language.md](language.md)). The bar restarts when any loaded config file changes; CSS reloads in
place.

| Format | Simple settings | Nested widget trees | Logic and custom widgets | Verdict |
| --- | --- | --- | --- | --- |
| **JavaScript (GJS)** | Good (object literals) | Good | Yes, in-process | **Chosen** |
| TOML | Excellent | Poor (`[[a.b.c]]` arrays) | No, needs a second language | Rejected; Ironbar ended up with TOML plus a scripting language |
| KDL | Good (familiar from Niri) | Good | No | Rejected |
| YAML | Good | Good | No | Rejected: indentation pitfalls, `no` becomes false |
| JSON | Fair | Fair | No | Rejected: no comments |

Example `~/.config/lunebar/init.js` (the schema and API names are drafts until #13):

```js
import bar from 'lunebar';
const { widgets: w, services: svc } = bar;

// A custom widget: polled in-process, with a rich dropdown.
// The tree is built once; properties given as functions re-run when the signals they read change.
const notifs = bar.poll({ every: '2m', init: [], fn: async () => {
    const r = await bar.http.get('https://api.github.com/notifications',
        { headers: { Authorization: `Bearer ${await bar.secret('gh_token')}` } });
    return r.json;
} });  // a signal

const github = w.button({
    name: 'github', icon: 'github',
    label: () => notifs.get().length > 0 ? String(notifs.get().length) : null,
    class: () => notifs.get().length > 0 ? 'alert' : null,
    dropdown: () =>  // built each time it opens
        w.each({ items: notifs, key: 'id', row: n =>  // n: a signal for one item
            w.row([
                w.label({ text: n.map(x => x.subject.title) }),
                w.label({ text: n.map(x => x.repository.name), class: 'muted' }),
            ]) }),
});

export default {
    bars: [{
        output: '*', position: 'top', height: 32,
        left:   [w.workspaces(), w.focused_window({ max_chars: 50 })],
        center: [w.clock({ format: '%a %d %b  %H:%M' })],  // built-in dropdown: the calendar
        right:  [github, w.tray(), w.volume({ scroll_step: 5 }),
                 w.network(), w.battery({ dropdown: false })],
    }],
    style: ['style.css', '~/.cache/matugen/colors.css'],  // reloaded in place
};
```

## Splitting the config into files

Modules in the config folder import each other with relative paths
(`import github from './widgets/github.js'`). The bar watches every file that was loaded, not just
`init.js`. CSS splits the same way with `@import`.

```
~/.config/lunebar/
├── init.js             // entry point: export default { bars, style }
├── bars.js             // layouts, per monitor
├── widgets/
│   ├── github.js       // one custom widget per file
│   └── home-assistant.js
├── services/
│   └── home-assistant.js  // custom services
├── hosts/
│   └── laptop.js       // per-machine overrides
├── style.css           // @import "colors.css"; @import "widgets.css";
└── widgets.css
```

```js
// init.js
import bar from 'lunebar';
import bars from './bars.js';

const host = await bar.try_import(`./hosts/${bar.hostname()}.js`);  // null if absent

export default bar.merge({ bars, style: ['style.css'] }, host?.default);
```

```js
// widgets/github.js
import bar from 'lunebar';
export default bar.widgets.button({ name: 'github', /* ... */ });
```
