// svc.notifications' mako and dunst adapters, each against a scripted copy of its daemon's object
// (host::fake_object) under the fake service's name on a private bus: count, DND, history, and
// the calls dismiss, clear and invoke make.

import { host, request } from 'lunebar:/lunebar/core/host.js';
import { Owner, root } from 'lunebar:/lunebar/reactive/owner.js';
import { dunst } from 'lunebar:/lunebar/services/notifications/dunst.js';
import { mako } from 'lunebar:/lunebar/services/notifications/mako.js';
import { dbus, effect } from 'lunebar';
import { assert_eq, run, settle, test, until } from '../harness.js';

/** @type {{ name: string, path: string }} */
const service = await request(root, 'dbus_service');
host.dbus_own(true);

const MAKO = '/fr/emersion/Mako';
const DUNST = '/org/freedesktop/Notifications';

const MAKO_XML = `<node><interface name="fr.emersion.Mako">
  <method name="DismissNotifications"><arg type="a{sv}" direction="in"/></method>
  <method name="InvokeAction"><arg type="u" direction="in"/><arg type="s" direction="in"/></method>
  <method name="ListHistory"><arg type="aa{sv}" direction="out"/></method>
  <method name="SetModes"><arg type="as" direction="in"/></method>
  <property name="Modes" type="as" access="read"/>
  <property name="Notifications" type="aa{sv}" access="read"/>
</interface></node>`;

const DUNST_XML = `<node><interface name="org.dunstproject.cmd0">
  <method name="NotificationClearHistory"/>
  <method name="NotificationListHistory"><arg type="aa{sv}" direction="out"/></method>
  <method name="NotificationRemoveFromHistory"><arg type="u" direction="in"/></method>
  <property name="paused" type="b" access="readwrite"/>
  <property name="displayedLength" type="u" access="read"/>
  <property name="waitingLength" type="u" access="read"/>
  <property name="historyLength" type="u" access="read"/>
</interface></node>`;

/** A mako notification as GVariant text. */
const MAIL = `{'id': <uint32 2>, 'app-name': <'Mail'>, 'app-icon': <'mail'>, 'summary': <'Hi'>,
  'body': <'there'>, 'urgency': <byte 2>, 'actions': <{'default': 'Open', 'reply': 'Reply'}>}`;
const OLD = `{'id': <uint32 1>, 'app-name': <'Chat'>, 'summary': <'Old'>, 'body': <''>,
  'urgency': <byte 0>, 'actions': <@a{ss} {}>}`;

/**
 * Reads `signals` in an effect, so the adapter runs, until the returned owner is disposed.
 *
 * @param {{ get(): unknown }[]} signals
 */
function reading(signals) {
    const owner = new Owner();
    owner.run(() => effect(() => signals.map((s) => s.get())));
    return owner;
}

/**
 * Waits for the live handles to come back to `before`; a command just run may still be exiting.
 *
 * @param {Record<string, number>} before
 */
async function drained(before) {
    const now = () => JSON.stringify(host.handle_counts());
    await settle();
    host.gc();
    await until(() => now() === JSON.stringify(before)).catch(() => {});
    assert_eq(host.handle_counts(), before, 'live handles after the last reader');
}

/** @param {string} path */
const calls = (path) => host.dbus_calls(path);

/** @param {unknown} list */
const ids = (list) =>
    /** @type {{ id: number, live: boolean }[]} */ (list).map((e) => [e.id, e.live]);

test('mako: history is shown + past, newest first, and its length the count', async () => {
    host.dbus_object(MAKO, MAKO_XML);
    host.dbus_property(MAKO, 'Modes', '@as []', true);
    host.dbus_property(MAKO, 'Notifications', `[${MAIL}]`, true);
    host.dbus_reply(MAKO, 'ListHistory', `([${OLD}],)`);
    const log = host.temp_dir();
    const makoctl = ['sh', '-c', `echo "$*" >>${log}/calls`, 'makoctl'];
    const a = mako({ bus: dbus.session, name: service.name, makoctl });
    const history = /** @type {import('lunebar:/lunebar/reactive/signal.js').Signal} */ (a.history);
    const before = host.handle_counts();
    const owner = reading([a.count, a.dnd, history]);
    // Shown and past both count.
    await until(() => a.count.peek() === 2);
    assert_eq(ids(history.peek()), [
        [2, true],
        [1, false],
    ]);
    const [mail] =
        /** @type {import('lunebar:/lunebar/services/notifications/index.js').Entry[]} */ (
            history.peek()
        );
    assert_eq(
        [mail.app, mail.app_icon, mail.summary, mail.urgency, mail.actions],
        [
            'Mail',
            'mail',
            'Hi',
            'critical',
            [
                { key: 'default', label: 'Open' },
                { key: 'reply', label: 'Reply' },
            ],
        ],
    );
    assert_eq(
        /** @type {{ time: unknown }[]} */ (history.peek()).map((e) => e.time),
        [null, null],
        'there before Lunebar: no time',
    );

    a.set_dnd(true);
    await until(() => calls(MAKO).includes("SetModes (['do-not-disturb'],)"));
    host.dbus_property(MAKO, 'Modes', "['do-not-disturb']", true);
    await until(() => a.dnd.peek() === true);

    a.invoke?.(2, 'reply');
    await until(() => calls(MAKO).includes("InvokeAction (2, 'reply')"));

    a.dismiss?.(1);
    await until(() => ids(history.peek()).length === 1);
    assert_eq([ids(history.peek()), a.count.peek()], [[[2, true]], 1], 'a past one is hidden');
    a.dismiss?.(2);
    await until(() => (host.read_text(`${log}/calls`) ?? '').includes('dismiss -n 2 --no-history'));

    // Its popup timed out: mako moves it into its history, and it still counts.
    host.dbus_reply(MAKO, 'ListHistory', `([${MAIL}, ${OLD}],)`);
    host.dbus_property(MAKO, 'Notifications', '@aa{sv} []', true);
    await until(() => JSON.stringify(ids(history.peek())) === '[[2,false]]');
    assert_eq(a.count.peek(), 1);

    // A new one: seen arriving, so it has a time.
    const NEW = MAIL.replace('uint32 2', 'uint32 9');
    host.dbus_property(MAKO, 'Notifications', `[${NEW}]`, true);
    await until(() => ids(history.peek())[0]?.[0] === 9);
    const fresh = Number(/** @type {{ time: number }[]} */ (history.peek())[0].time);
    assert_eq(Math.abs(Date.now() / 1000 - fresh) < 5, true, 'a new one: when it came');
    host.dbus_property(MAKO, 'Notifications', '@aa{sv} []', true);

    a.clear?.();
    await until(() => ids(history.peek()).length === 0 && a.count.peek() === 0);
    await until(() =>
        calls(MAKO).includes("DismissNotifications ({'all': <true>, 'history': <false>},)"),
    );
    owner.dispose();
    await drained(before);
});

test('dunst: count is displayed + waiting + history; DND is paused; history by length', async () => {
    host.dbus_object(DUNST, DUNST_XML);
    host.dbus_property(DUNST, 'paused', 'false', false);
    host.dbus_property(DUNST, 'displayedLength', 'uint32 1', false);
    host.dbus_property(DUNST, 'waitingLength', 'uint32 1', false);
    host.dbus_property(DUNST, 'historyLength', 'uint32 1', false);
    const chat = `{'id': <5>, 'appname': <'Chat'>, 'summary': <'Yo'>, 'body': <'sup'>,
      'icon_path': <'/icons/chat.png'>, 'timestamp': <int64 1000000000>, 'urgency': <'CRITICAL'>}`;
    host.dbus_reply(DUNST, 'NotificationListHistory', `([${chat}],)`);
    const a = dunst({ bus: dbus.session, name: service.name, uptime: async () => 1060 });
    const history = /** @type {import('lunebar:/lunebar/reactive/signal.js').Signal} */ (a.history);
    const before = host.handle_counts();
    const owner = reading([a.count, a.dnd, history]);
    await until(() => a.count.peek() === 3 && Array.isArray(history.peek()));
    const [entry] =
        /** @type {import('lunebar:/lunebar/services/notifications/index.js').Entry[]} */ (
            history.peek()
        );
    const ago = Date.now() / 1000 - Number(entry.time);
    assert_eq(
        [entry.id, entry.app, entry.app_icon, entry.urgency, entry.live, entry.actions],
        [5, 'Chat', '/icons/chat.png', 'critical', false, []],
    );
    assert_eq(ago > 55 && ago < 65, true, `60 s ago, from the boot clock (${ago})`);

    a.set_dnd(true);
    await until(() => a.dnd.peek() === true);
    assert_eq(calls(DUNST).includes('set paused true'), true);

    a.dismiss?.(5);
    a.clear?.();
    await until(() => calls(DUNST).includes('NotificationClearHistory ()'));
    assert_eq(calls(DUNST).includes('NotificationRemoveFromHistory (5,)'), true);

    host.dbus_reply(DUNST, 'NotificationListHistory', '(@aa{sv} [],)');
    host.dbus_property(DUNST, 'historyLength', 'uint32 0', false);
    await until(() => ids(history.peek()).length === 0 && a.count.peek() === 2);
    owner.dispose();
    await drained(before);
});

await run();
