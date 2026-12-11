// A config as a user writes one, type-checked against the generated types/lunebar.d.ts alone
// (tools/types/jsconfig.json, the settings `lunebar init` writes). Each @ts-expect-error is a
// mistake the types must catch: tsc fails if it doesn't.
import { derive, http, icon, poll, secret, state, svc, w } from 'lunebar';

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
