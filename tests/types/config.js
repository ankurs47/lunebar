// A config as a user writes one, type-checked against the generated types/lunebar.d.ts alone
// (tools/types/jsconfig.json, the settings `lunebar init` writes). Each @ts-expect-error is a
// mistake the types must catch: tsc fails if it doesn't.
import { check, derive, http, icon, poll, secret, state, svc, w } from 'lunebar';

const notifs = poll(
    '2m',
    function* () {
        const token = yield secret('gh_token');
        return yield http.json('https://api.github.com/notifications', {
            headers: { Authorization: `Bearer ${token}` },
        });
    },
    { init: [] },
);
const items = notifs.map((list) =>
    list.map((n) => ({ id: n.id, title: n.subject.title, url: n.subject.url })),
);
const muted = state(false);
const volume = derive(() => (muted.get() ? 0 : svc.audio.volume.get()));

const github = w.button([w.icon(icon.github), items.map((n) => n.length || '')], {
    name: 'github',
    status: notifs,
    class: { alert: () => items.get().length > 0 },
    dropdown: () =>
        w.column(
            w.each(items, (n) =>
                w.button(w.label(n.title, { max_chars: 60 }), {
                    on_click: ['xdg-open', n.url],
                }),
            ),
        ),
});

// @ts-expect-error: not a service
svc.bluetooth_typo;
// Internals are stripped (@internal), so a config can't reach them.
// @ts-expect-error: a poll's scheduling
notifs.schedule;
// @ts-expect-error: a derive's computation
volume.compute;
// @ts-expect-error: a blueprint's primitive
github.primitive;
// @ts-expect-error: an icon reference's parts
icon.github.kind;
// Widget arguments are typed from the checks that check them at the call.
w.label('cpu', { max_chars: 10, wrap: muted, xalign: () => 0.5 });
w.row([w.label('a'), null, false && w.label('b'), ['nested']], { gap: 'sm', dropdown: false });
w.battery({ warning: 20, status: notifs });
// @ts-expect-error: a misspelt option
w.label('x', { max_char: 3 });
// @ts-expect-error: spacing is no option; gap is a step
w.row([], { spacing: 4 });
// @ts-expect-error: a gap is a step, not pixels
w.row([], { gap: 4 });
// @ts-expect-error: not a step
w.grid([], { gap: 'huge' });
w.column([], { gap: () => (muted.get() ? null : 'lg') });
// @ts-expect-error: a built-in's own option, of the wrong type
w.battery({ warning: 'low' });
// @ts-expect-error: a status is a poll, a source or an action
w.label('x', { status: 3 });
// @ts-expect-error: too many arguments
w.label('x', {}, {});

// A widget of the config's own is typed from its checks, `check`'s or its own.
/** @type {import('lunebar').Check<number>} */
const percent = (v) => (typeof v === 'number' && v >= 0 && v <= 100 ? null : 'a percent');
const gauge = w.define('gauge', {
    content: [percent],
    options: { label: check.optional(check.string) },
    render: ([value], { label }) => w.label(`${label ?? ''} ${value}%`),
});
gauge(50, { label: 'CPU', class: 'cpu' });
// @ts-expect-error: the content is a percent
gauge('half');
// @ts-expect-error: label is a string
gauge(50, { label: 3 });
// @ts-expect-error: a blueprint is opaque, not any object
/** @type {ReturnType<typeof w.row>} */ const _not_a_blueprint = {};

/** @type {import('lunebar').Config} */
export default {
    bars: {
        main: {
            output: { model: /U2723QE/ },
            left: [w.workspaces(), w.label(volume)],
            center: [w.clock()],
            right: [github, w.tray(), w.group([w.volume(), w.network()])],
            collapse: ['github'],
        },
        laptop: {
            output: 'eDP-1',
            // @ts-expect-error: a height is a number of pixels
            height: 'tall',
        },
    },
    theme: 'nord',
};

// A per-host file's override: `null` removes a key, a bar or a bar's key.
/** @type {import('lunebar').ConfigOverride} */
export const host = {
    theme: null,
    bars: { laptop: null, main: { height: 24, collapse: null } },
};
/** @type {import('lunebar').ConfigOverride} */
// @ts-expect-error: not a bar key
export const unknown_key = { bars: { main: { size: 24 } } };
