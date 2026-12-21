type Writable$1<T = any> = Signal$3<T> & {
    set: (value: T) => unknown;
    update: (fn: (value: T) => T) => unknown;
    toggle: () => unknown;
};
/**
 * A signal with `set`, `update` and `toggle`: a State, a WritableView or a service's writable field.
 *
 * @template [T=any]
 * @typedef {Signal<T> & { set: (value: T) => unknown, update: (fn: (value: T) => T) => unknown, toggle: () => unknown }} Writable
 */
/** Marks a signal `is_writable` accepts: it has `set`, `update` and `toggle`. */
declare const WRITABLE: unique symbol;
/**
 * A reactive value (api.md, "Reactivity"): `get()` reads it and subscribes the computation running
 * now, `peek()` reads it without subscribing. `State`, `Derive` and sources are signals.
 *
 * @template [T=any]
 */
declare class Signal$3<T = any> {
    #private;
    /**
     * The current value; subscribes the running derive or effect.
     *
     * @returns {T}
     */
    get(): T;
    /**
     * The current value, without subscribing; undefined while pending.
     *
     * @returns {T}
     */
    peek(): T;
    /**
     * A signal of whether this one is pending: a read of it would throw PENDING. Made on first
     * access.
     *
     * @returns {Derive<boolean>}
     */
    get pending(): Derive$1<boolean>;
    /**
     * A signal of `fn(value)`: `bar.derive(() => fn(s.get()))`.
     *
     * @template U
     * @param {(value: T) => U} fn
     * @returns {Derive<U>}
     */
    map<U>(fn: (value: T) => U): Derive$1<U>;
    /**
     * A signal of `a` while this one is truthy, else `b`.
     *
     * @template A, B
     * @param {A} a
     * @param {B} b
     * @returns {Derive<A | B>}
     */
    choose<A, B>(a: A, b: B): Derive$1<A | B>;
    /**
     * Resolves with the value: at once unless pending, else at the first value, rejecting after
     * READY_TIMEOUT_S.
     *
     * @returns {Promise<T>}
     */
    ready(): Promise<T>;
}
/**
 * A signal that holds what was set: a state, or a source's latest value.
 *
 * @template [T=any]
 * @extends {Signal<T>}
 */
declare class Cell<T = any> extends Signal$3<T> {
    /** @param {T} init PENDING for a cell pending until its first write */
    constructor(init: T);
    /** @returns {T} */
    get(): T;
    /** @returns {T} */
    peek(): T;
}
/**
 * A writable signal: `bar.state(init)`. A service's writable field has the same `set`, `update`
 * and `toggle` (feed.js).
 *
 * @template [T=any]
 * @extends {Cell<T>}
 */
declare class State$2<T = any> extends Cell<T> {
    /** @returns {true} */
    get [WRITABLE](): true;
    /** @param {T} value */
    set(value: T): void;
    /** @param {(value: T) => T} fn */
    update(fn: (value: T) => T): void;
    /** Sets a boolean to its opposite. */
    toggle(): void;
}
/**
 * A read-only signal computed from others, cached while subscribed: `bar.derive(fn)`.
 *
 * @template [T=any]
 * @extends {Signal<T>}
 */
declare class Derive$1<T = any> extends Signal$3<T> {
    /** @returns {T} */
    get(): T;
}
/**
 * A signal that can be set, whatever holds the value: `set`, `update` and `toggle` as a State's,
 * with `write(value)` doing the setting (a service's request, a D-Bus property set). The value
 * is `source`'s, so it moves when `source` does, not when `write` is called.
 *
 * @template [T=any]
 * @template [R=unknown] what `write` returns, and so `set`
 * @extends {Derive<T>}
 */
declare class WritableView<T = any, R = unknown> extends Derive$1<T> {
    /** @returns {true} */
    get [WRITABLE](): true;
    /**
     * @param {Signal<T>} source
     * @param {(value: T) => R} write
     */
    constructor(source: Signal$3<T>, write: (value: T) => R);
    /**
     * @param {T} value
     * @returns {R} what `write` returned
     */
    set(value: T): R;
    /** @param {(value: T) => T} fn */
    update(fn: (value: T) => T): R;
    /** Sets a boolean to its opposite. */
    toggle(): R;
}

type Check$4<T = unknown> = ((value: unknown) => string | null) & {
    readonly passes?: T;
};
type ClassNames = string | Record<string, unknown> | null | undefined;
/**
 * @template {string} C
 * @param {...C} choices
 * @returns {Check<C>}
 */
declare function one_of<C extends string>(...choices: C[]): Check$4<C>;

/**
 * Runs `fn` when the current owner is disposed, or before the effect running now runs again.
 *
 * @param {() => void} fn
 */
declare function on_cleanup(fn: () => void): void;

/** The rejection of work cancelled because its owner was disposed; never logged. */
declare class AbortError extends Error {
    /** A short text to show (api.md, "Errors"). */
    reason: string;
    constructor(message?: string);
}
/** A `pick` program that failed to compile or run (pick.js). */
declare class PickError extends Error {
    /** A short text to show (api.md, "Errors"). */
    reason: string;
    /** @param {string} message */
    constructor(message: string);
}

type Output = {
    connector: string;
    make: string;
    model: string;
    description: string;
};

type Context$1 = {
    output: Output;
    bar: string;
};

type Check$3<T = unknown> = Check$4<T>;
type Prop<T = unknown, R extends boolean = boolean> = {
    check: Check$3<T>;
    /**
     * whether a signal or function is read for the value; otherwise a function
     * is the value itself (a handler)
     */
    reactive: R;
};
type Given$1<P> = P extends Prop<infer T, true> ? T | Signal$3<T> | (() => T) : P extends Prop<infer T, false> ? T : never;

declare const CODEPOINTS: Readonly<{
    alert: 983080;
    app_generic: 985286;
    battery_10: 983162;
    battery_20: 983163;
    battery_30: 983164;
    battery_40: 983165;
    battery_50: 983166;
    battery_60: 983167;
    battery_70: 983168;
    battery_80: 983169;
    battery_90: 983170;
    battery_100: 983161;
    battery_alert: 987340;
    battery_charging_10: 985244;
    battery_charging_20: 983174;
    battery_charging_30: 983175;
    battery_charging_40: 983176;
    battery_charging_50: 985245;
    battery_charging_60: 983177;
    battery_charging_70: 985246;
    battery_charging_80: 983178;
    battery_charging_90: 983179;
    battery_charging_100: 983173;
    battery_unknown: 983185;
    bell: 983194;
    bell_off: 983195;
    bell_unread: 987499;
    bluetooth: 983215;
    bluetooth_connected: 983217;
    bluetooth_off: 983218;
    bring_here: 986542;
    brightness_high: 983264;
    brightness_low: 983262;
    brightness_medium: 983263;
    calendar: 983277;
    check: 983340;
    chevron_down: 983360;
    chevron_left: 983361;
    chevron_right: 983362;
    chevron_up: 983363;
    close: 983382;
    copy: 983439;
    cpu: 62652;
    devices: 987056;
    disk: 983754;
    ethernet: 983552;
    ethernet_lock: 984450;
    fan: 983568;
    gamepad: 983703;
    github: 62472;
    headphones: 983755;
    headset: 983758;
    humidity: 984462;
    keyboard: 983820;
    lightbulb: 983861;
    lock: 983870;
    logout: 983875;
    memory: 985262;
    mic: 983916;
    mic_muted: 983917;
    mouse: 983933;
    music: 983943;
    network_offline: 983833;
    new_window: 984012;
    pause: 984036;
    phone: 983324;
    play: 984074;
    power: 984101;
    power_balanced: 984529;
    power_performance: 988382;
    power_saver: 983850;
    radio_off: 984125;
    radio_on: 984126;
    refresh: 984144;
    repeat: 984150;
    repeat_once: 984152;
    restart: 984841;
    saved: 983232;
    settings: 984211;
    shuffle: 984223;
    skip_next: 984237;
    skip_previous: 984238;
    sleep: 985348;
    speaker: 984259;
    stay_awake_off: 983561;
    stay_awake_on: 983560;
    sunrise: 984476;
    sunset: 984475;
    swap: 984289;
    temperature: 984335;
    tv: 984322;
    umbrella: 984394;
    uv: 989182;
    volume_high: 984446;
    volume_low: 984447;
    volume_medium: 984448;
    volume_muted: 984449;
    vpn: 984450;
    weather_clear: 984473;
    weather_clear_night: 984468;
    weather_cloudy: 984464;
    weather_fog: 984465;
    weather_hail: 984466;
    weather_partly_cloudy: 984469;
    weather_partly_cloudy_night: 986929;
    weather_pouring: 984470;
    weather_rain: 984471;
    weather_sleet: 984703;
    weather_snow: 984472;
    weather_storm: 984702;
    weather_unknown: 986927;
    wifi_off: 984490;
    wifi_strength_0: 985391;
    wifi_strength_0_lock: 985388;
    wifi_strength_1: 985375;
    wifi_strength_1_lock: 985377;
    wifi_strength_2: 985378;
    wifi_strength_2_lock: 985380;
    wifi_strength_3: 985381;
    wifi_strength_3_lock: 985383;
    wifi_strength_4: 985384;
    wifi_strength_4_lock: 985386;
    wind: 984477;
}>;

/** An icon reference: what `bar.icon` hands out, accepted wherever an icon is. */
declare class IconRef {
    #private;
}
declare const helpers: Readonly<{
    /**
     * The battery icon for `percent`, in steps of ten.
     *
     * @param {number | null} percent `null` without a battery
     * @param {{ charging?: boolean }} [opts]
     */
    battery(percent: number | null, opts?: {
        charging?: boolean;
    }): IconRef;
    /**
     * @param {number | null} level percent
     * @param {boolean} [muted]
     */
    volume(level: number | null, muted?: boolean): IconRef;
    /**
     * The Wi-Fi signal for `strength`; with `lock`, the same bars with a lock drawn in (a VPN up).
     *
     * @param {number | null} strength percent; `null` when there's no Wi-Fi
     * @param {{ lock?: boolean }} [opts]
     */
    wifi(strength: number | null, opts?: {
        lock?: boolean;
    }): IconRef;
    /** @param {number | null} level percent */
    brightness(level: number | null): IconRef;
    /**
     * The installed app's icon, found from its `app_id` (icons.md, "Resolving").
     *
     * @param {string} app_id
     */
    app(app_id: string): IconRef;
    /**
     * A Nerd Font glyph, or `fallback` where no installed font has it.
     *
     * @param {number} codepoint
     * @param {unknown} [fallback] a reference or theme name; nothing by default
     */
    glyph(codepoint: number, fallback?: unknown): IconRef;
}>;
type Icons = {
    readonly [name in keyof typeof CODEPOINTS]: IconRef;
} & {
    readonly [name: string]: IconRef;
} & typeof helpers;
/**
 * @typedef {{ readonly [name in keyof typeof CODEPOINTS]: IconRef }
 *   & { readonly [name: string]: IconRef } & typeof helpers} Icons
 */
/** `bar.icon`: `bar.icon.cpu`, `bar.icon.battery(54)`, `bar.icon.app('firefox')`, ... */
declare const icon: Icons;

type AnyProp = Prop<any, boolean>;
type Child$1 = Blueprint | string | number | Signal$3 | IconRef | ((ctx: Context$1) => unknown);
type Children = Child$1 | null | undefined | boolean | readonly Children[];
/**
 * @typedef {import('./props.js').Prop<any, boolean>} AnyProp
 */
/**
 * How a primitive is made and built. `C` and `P` are its content and props, for the type of the
 * function `define` makes.
 *
 * @template {readonly string[]} [C=readonly string[]]
 * @template {Record<string, AnyProp>} [P=Record<string, AnyProp>]
 * @typedef {object} Primitive
 * @property {string} type `'label'`, as in `w.label`
 * @property {P} props its options, common ones included
 * @property {C} content what the arguments before the options set, in order; `children` is the
 *   children: `w.label(text, options)`, `w.row(children, options)`, `w.each(items, row)`
 * @property {(bp: Blueprint, mount: import('./mount.js').Mount,
 *   range?: import('./range.js').Range) => any} build makes its GTK widget, or for a structure
 *   primitive (`w.each`) fills `range`
 * @property {boolean} [structure] it inserts children into its parent instead of being a widget
 * @property {string[]} [required] the content that must be given: `w.stack`'s pages
 * @property {(props: Record<string, unknown>) => string | null} [check] what the props together
 *   must be, else what's wrong: an input with nothing to set
 */
/**
 * A child as given in a children array: a blueprint, text or a signal of it (a label), a
 * `bar.icon` reference (an icon), or a component function.
 *
 * @typedef {Blueprint | string | number | Signal | IconRef
 *   | ((ctx: import('./mount.js').Context) => unknown)} Child
 */
/**
 * Children as a widget takes them: a child, or a list of children and lists, where `null`,
 * `undefined` and booleans are dropped (`cond && w.label(...)`).
 *
 * @typedef {Child | null | undefined | boolean | readonly Children[]} Children
 */
declare class Blueprint {
    #private;
}
type Content$1<C extends readonly string[], P extends Record<string, AnyProp>> = {
    [K in keyof C]?: C[K] extends 'children' ? Children : C[K] extends keyof P ? Given$1<P[C[K]]> : unknown;
};
type Options$1<P extends Record<string, AnyProp>, C extends readonly string[]> = {
    [K in Exclude<keyof P, C[number]>]?: Given$1<P[K]>;
};
type WidgetFunction<C extends readonly string[], P extends Record<string, AnyProp>> = (...args: [...Content$1<C, P>, Options$1<P, C>?]) => Blueprint;

type BarConfig$1 = {
    /**
     * which outputs get this bar; every output by default
     */
    output?: unknown;
    position?: 'top' | 'bottom';
    /**
     * thickness in pixels; unset, the content's natural height
     */
    height?: number;
    layer?: 'background' | 'bottom' | 'top' | 'overlay';
    /**
     * reserves the bar's space so windows don't cover it
     */
    exclusive?: boolean;
    margin?: number | {
        top?: number;
        right?: number;
        bottom?: number;
        left?: number;
    };
    /**
     * layer-shell namespace, for compositor rules
     */
    namespace?: string;
    /**
     * extra CSS classes on the bar's window
     */
    class?: string | string[];
    hide_on_fullscreen?: boolean;
    blur?: boolean;
    /**
     * `false` leaves `w.errors` off this bar
     */
    errors?: boolean;
    left?: Child$1[];
    center?: Child$1[];
    right?: Child$1[];
    /**
     * widget names to drop, first first, when the sides crowd the centre
     */
    collapse?: string[];
};
type Config$1 = {
    /**
     * bars by name
     */
    bars?: Record<string, BarConfig$1>;
    /**
     * a folder in themes/, else a built-in theme
     */
    theme?: string | Signal$3 | (() => string);
    /**
     * `false` drops the shipped base stylesheet
     */
    base_style?: boolean;
    /**
     * `{ style, names, apps }`
     */
    icons?: object;
    icon_theme?: string;
    /**
     * service options by service name
     */
    services?: Record<string, object>;
    log_level?: 'debug' | 'info' | 'warn' | 'error' | Record<string, string>;
    notify_errors?: boolean;
};
type ConfigOverride$1 = {
    [K in Exclude<keyof Config$1, 'bars'>]?: Config$1[K] | null;
} & {
    bars?: Record<string, { [K in keyof BarConfig$1]?: BarConfig$1[K] | null; } | null> | null;
};

type Phase = 'pending' | 'failed' | 'stale';
type StatusReport = {
    /**
     * null when it has a value and the
     * last run didn't fail
     */
    phase: Signal$3<Phase | null>;
    /**
     * the last failure, tracked; null when none
     */
    error: () => unknown;
    /**
     * when the last run failed, in ms since the epoch; null
     * for work that has no "ago" (an action)
     */
    failed_at: () => number | null;
};
type StatusProtocol = {
    [STATUS]: () => StatusReport;
};
/** @typedef {'pending' | 'failed' | 'stale'} Phase */
/**
 * @typedef {object} StatusReport
 * @property {import('./signal.js').Signal<Phase | null>} phase null when it has a value and the
 *   last run didn't fail
 * @property {() => unknown} error the last failure, tracked; null when none
 * @property {() => number | null} failed_at when the last run failed, in ms since the epoch; null
 *   for work that has no "ago" (an action)
 */
/** @typedef {{ [STATUS]: () => StatusReport }} StatusProtocol */
/** The key of the method a status provider has. */
declare const STATUS: unique symbol;

type Signal$2<T = any> = Signal$3<T>;
type SourceOptions<T = any> = {
    /**
     * the value before the first `set`; without it, pending until then
     */
    init?: T;
    /**
     * runs under the source's own owner
     * while anything subscribes; may be a generator
     */
    start: (set: (value: T) => void) => unknown;
    /**
     * how long it keeps running after the last subscriber goes
     */
    linger?: number | string;
    /**
     * called when it stops, for `family`
     */
    on_stop?: () => void;
};
/**
 * A read-only signal whose `start(set)` runs while anything subscribes: `bar.source(opts)`.
 *
 * @template [T=any]
 * @extends {Cell<T>}
 */
declare class Source$1<T = any> extends Cell<T> {
    get(): T;
    /** @returns {import('./status_protocol.js').StatusReport} a plain source never fails */
    [STATUS](): StatusReport;
    /** Resolves with a fresh value: at once while running with one, else after starting. */
    ready(): Promise<any>;
}
/**
 * `bar.source(start, { init, linger })`.
 *
 * @template T
 * @param {SourceOptions<T>['start']} start
 * @param {{ init?: T, linger?: number | string }} [opts]
 * @returns {Source<T>}
 */
declare function source<T>(start: SourceOptions<T>['start'], opts?: {
    init?: T;
    linger?: number | string;
}): Source$1<T>;
/**
 * `bar.family(make, { linger })`: a function of a key that returns one shared signal per key. The
 * first read of a key's signal runs `make(...key)` under the owner `family` was called in; the
 * signal is forgotten `linger` after its last subscriber goes.
 *
 * @template {unknown[]} K
 * @template R
 * @param {(...key: K) => Signal<R>} make
 * @param {{ linger?: number | string }} [opts]
 * @returns {(...key: K) => Source<R>}
 */
declare function family<K extends unknown[], R>(make: (...key: K) => Signal$2<R>, opts?: {
    linger?: number | string;
}): (...key: K) => Source$1<R>;
/**
 * `bar.history(value, n)`: a signal of the last `n` values of `value` (a signal, a function made
 * into a derive, or a value), oldest first, gathered while it is read. A source's every update is
 * recorded, a repeat of the last value too, so a sampled source gives one point per tick; any
 * other signal, a derive of a source included, records when it changes.
 *
 * @template T
 * @param {import('./signal.js').Signal<T> | (() => T) | T} value
 * @param {number} n
 * @returns {Source<T[]>}
 */
declare function history<T>(value: Signal$3<T> | (() => T) | T, n: number): Source$1<T[]>;

/**
 * A signal of what a function last returned, re-run while read: `bar.derive(function* ...)`, and
 * `bar.poll`'s with a schedule.
 *
 * @template [T=any]
 * @extends {Source<T>}
 */
declare class AsyncDerive<T = any> extends Source$1<T> {
    /**
     * The last run's failure, or `null` since the last success.
     *
     * @type {State<any>} an Error usually, but anything can be thrown
     */
    error: State$2<any>;
    /**
     * When the last run succeeded, in ms since the epoch; pending until one does.
     *
     * @type {State<number>}
     */
    updated: State$2<number>;
    /**
     * Runs it again now (in the next flush) while read; bound, so it can be a handler. A poll
     * that isn't running starts, and its next tick is no longer waited for.
     */
    refresh: () => void;
    /** @returns {import('./status_protocol.js').StatusReport} */
    [STATUS](): StatusReport;
}

type Action<A extends unknown[], T> = ((...args: A) => Promise<T | undefined>) & {
    running: State$2<boolean>;
    error: State$2<any>;
    cancel: () => void;
} & StatusProtocol;
/**
 * @template {unknown[]} A
 * @template T
 * @typedef {((...args: A) => Promise<T | undefined>) & {
 *   running: State<boolean>, error: State<any>, cancel: () => void }
 *   & import('../reactive/status_protocol.js').StatusProtocol} Action
 */
/**
 * `bar.action(fn)`: a function running `fn` with its arguments, at most one run at a time. Its
 * Promise never rejects: a failure sets `error` and resolves `undefined`.
 *
 * @template {unknown[]} A
 * @template T
 * @param {(...args: A) => Generator<unknown, T, any> | Promise<T> | T} fn
 * @returns {Action<A, T>}
 */
declare function action<A extends unknown[], T>(fn: (...args: A) => Generator<unknown, T, any> | Promise<T> | T): Action<A, T>;

type Arming = {
    /**
     * the armed key, or `null`
     */
    armed: State$2<string | null>;
    /**
     * runs `run` if `key` is armed
     * (returning its result), else arms `key`
     */
    press: (key: string, run: () => unknown) => unknown;
    disarm: () => void;
    /**
     * a line that drains
     * over the timeout while `key` is armed, hidden otherwise
     */
    line: (key: string) => Blueprint;
};
/**
 * @typedef {object} Arming
 * @property {State<string | null>} armed the armed key, or `null`
 * @property {(key: string, run: () => unknown) => unknown} press runs `run` if `key` is armed
 *   (returning its result), else arms `key`
 * @property {() => void} disarm
 * @property {(key: string) => import('../widgets/runtime/blueprint.js').Blueprint} line a line that drains
 *   over the timeout while `key` is armed, hidden otherwise
 */
/**
 * `bar.arming({ timeout })`: `timeout` is 3 s by default.
 *
 * @param {{ timeout?: number | string }} [options]
 * @returns {Arming}
 */
declare function arming(options?: {
    timeout?: number | string;
}): Arming;

type Target = {
    output?: string;
};
/**
 * `bar.dropdown`: open, close and toggle a dropdown by its widget's name, and `current`, the open
 * one's name. The output defaults to the focused one, else the first bar's that has it.
 */
declare const dropdown$1: Readonly<{
    /**
     * @param {string} name
     * @param {Target} [options]
     */
    open: (name: string, options?: Target) => void;
    /**
     * @param {string} [name] the open one when not given
     * @param {Target} [options]
     */
    close: (name?: string, options?: Target) => void;
    /**
     * @param {string} name
     * @param {Target} [options]
     */
    toggle: (name: string, options?: Target) => void;
    current: Derive$1<string | null>;
}>;

/**
 * `level` as `'40%'`.
 *
 * @param {number | null} level
 */
declare function percent(level: number | null): string;
/**
 * `seconds` as `'2 h 10 min'`, `'40 min'` or `'1 h'`, at least a minute; with `style: 'clock'`,
 * as `'3:45'` or `'1:02:03'`.
 *
 * @param {number | null} seconds
 * @param {{ style?: 'words' | 'clock' }} [opts]
 */
declare function duration(seconds: number | null, opts?: {
    style?: 'words' | 'clock';
}): string;
/**
 * `count` bytes in binary units: `'512 B'`, `'1.5 GiB'`, `'12 GiB'` (one decimal below 10).
 *
 * @param {number | null} count
 */
declare function bytes(count: number | null): string;
/**
 * `per_second` bytes a second in decimal units, as network tools show them: `'12 B/s'`,
 * `'340 KB/s'`, `'1.2 MB/s'` (one decimal below 100).
 *
 * @param {number | null} per_second
 */
declare function rate(per_second: number | null): string;
/**
 * `degrees` as `'45°C'`.
 *
 * @param {number | null} degrees
 */
declare function celsius(degrees: number | null): string;
/**
 * How long before `now` the time `ms` was: `'just now'` under a minute, then `'5 min ago'`,
 * `'3 h ago'`, `'2 d ago'`. Both are ms since the epoch.
 *
 * @param {number | null} ms
 * @param {number} [now]
 */
declare function ago(ms: number | null, now?: number): string;
/**
 * `when` in a strftime `format` (GLib's, localized): `when` is ms since the epoch, or a
 * `'YYYY-MM-DD'` date, read as that day's local midnight. `timezone` is an IANA name, for an
 * instant; local time by default.
 *
 * @param {number | string | null} when
 * @param {string} format
 * @param {{ timezone?: string }} [opts]
 */
declare function time(when: number | string | null, format: string, opts?: {
    timezone?: string;
}): string;
/**
 * An IANA time zone GLib knows: a check.
 *
 * @param {unknown} v
 * @returns {string | null}
 */
declare function time_zone$1(v: unknown): string | null;

declare const format_d_ago: typeof ago;
declare const format_d_bytes: typeof bytes;
declare const format_d_celsius: typeof celsius;
declare const format_d_duration: typeof duration;
declare const format_d_percent: typeof percent;
declare const format_d_rate: typeof rate;
declare const format_d_time: typeof time;
declare namespace format_d {
  export {
    format_d_ago as ago,
    format_d_bytes as bytes,
    format_d_celsius as celsius,
    format_d_duration as duration,
    format_d_percent as percent,
    format_d_rate as rate,
    format_d_time as time,
    time_zone$1 as time_zone,
  };
}

/**
 * A class object with one entry per level, true while `value` has reached that level and no more
 * severe one: at or above its threshold, or at or below with `below` (a battery running low).
 *
 * @param {unknown} value a number, or a signal or function of one
 * @param {Record<string, number>} thresholds such as `{ warning: 70, critical: 90 }`
 * @param {{ below?: boolean }} [opts]
 * @returns {Record<string, () => boolean>}
 */
declare function levels(value: unknown, thresholds: Record<string, number>, opts?: {
    below?: boolean;
}): Record<string, () => boolean>;

/**
 * The tone a value has reached: the most severe tone whose threshold it has passed, or `null`
 * while the value is not a number or reaches none. `below` reads low-is-bad (`{ warning: 20,
 * danger: 10 }`); most severe is the highest threshold, or the lowest with `below`.
 *
 * @param {unknown} value a number, or a signal or function of one
 * @param {Record<string, number>} thresholds thresholds by tone name, such as `{ warning: 70 }`
 * @param {{ below?: boolean }} [opts]
 * @returns {import('../reactive/signal.js').Signal<string | null>}
 */
declare function tone(value: unknown, thresholds: Record<string, number>, opts?: {
    below?: boolean;
}): Signal$3<string | null>;

type App = {
    /**
     * the desktop id, without `.desktop`
     */
    id: string;
    name: string;
    /**
     * a theme icon name or a path
     */
    icon: string | null;
    /**
     * its desktop actions
     * ("New Private Window")
     */
    actions: readonly Readonly<{
        id: string;
        name: string;
    }>[];
    /**
     * starts the app
     */
    launch: () => void;
    /**
     * starts one of its `actions`
     */
    launch_action: (id: string) => void;
};
/**
 * @typedef {object} App
 * @property {string} id the desktop id, without `.desktop`
 * @property {string} name
 * @property {string | null} icon a theme icon name or a path
 * @property {readonly Readonly<{ id: string, name: string }>[]} actions its desktop actions
 *   ("New Private Window")
 * @property {() => void} launch starts the app
 * @property {(id: string) => void} launch_action starts one of its `actions`
 */
/**
 * The app `app_id` belongs to, or null; ends with the calling owner.
 *
 * @param {string} app_id a window's `app_id`
 * @returns {Promise<App | null>}
 */
declare function lookup(app_id: string): Promise<App | null>;
/** `bar.apps.lookup(app_id)`. */
declare const apps: Readonly<{
    lookup: typeof lookup;
}>;

type Caps = {
    /**
     * `svc.compositor.workspaces`, `focus_workspace()`
     */
    workspaces: boolean;
    /**
     * `windows`, `focused_window`, `window.focus()`, `window.close()`
     */
    windows: boolean;
    /**
     * windows report `workspace`
     */
    window_workspaces: boolean;
    /**
     * `window.move_to(workspace_id)`
     */
    move_windows: boolean;
    /**
     * windows and workspaces report `urgent`
     */
    urgent: boolean;
    /**
     * windows report `fullscreen`, so `hide_on_fullscreen` works
     */
    fullscreen: boolean;
    /**
     * windows report `column` in a scrolling layout
     */
    columns: boolean;
    /**
     * `keyboard_layout`, `keyboard_layouts`, switching
     */
    keyboard_layout: boolean;
    /**
     * `mode`: Sway's binding mode, Hyprland's submap
     */
    modes: boolean;
    /**
     * `overview`, `toggle_overview()`
     */
    overview: boolean;
    /**
     * `power_off_monitors()`
     */
    power_off_monitors: boolean;
    /**
     * `quit()`: ends the session
     */
    quit: boolean;
    /**
     * the bar can ask for blur behind it
     */
    blur: boolean;
    /**
     * an open dropdown receives keys
     */
    popup_keys: boolean;
    /**
     * a `w.entry` in a dropdown receives keys
     */
    entry_keys: boolean;
    /**
     * per-window capture is possible
     */
    window_capture: boolean;
    /**
     * `svc.power.stay_awake` can keep the session from idling
     */
    stay_awake: boolean;
};
/** The running backend's capabilities. */
declare const caps: Readonly<Caps>;

/** What `bus.proxy` resolves with. */
declare class DBusProxy {
    /**
     * Every property by name, all at once.
     *
     * @type {State<Record<string, unknown>>}
     */
    properties: State$2<Record<string, unknown>>;
    /** @param {string} name */
    prop(name: string): WritableView<any, Promise<void>>;
    /**
     * Calls `method`: its value, a list when it answers several, `undefined` for none.
     *
     * @param {string} method
     * @param {...unknown} args
     * @returns {Promise<any>}
     */
    call(method: string, ...args: unknown[]): Promise<any>;
    /**
     * `fn(...args)` on each `signal`, until the current owner is disposed.
     *
     * @param {string} signal
     * @param {(...args: any[]) => unknown} fn may be a generator
     */
    on(signal: string, fn: (...args: any[]) => unknown): void;
}
declare class Bus {
    /**
     * A proxy for `iface` at `path` of `name`; both default from `name`
     * (`org.freedesktop.UPower` → `/org/freedesktop/UPower`).
     *
     * @param {string} name
     * @param {{ path?: string, iface?: string }} [opts]
     * @returns {Promise<DBusProxy>}
     */
    proxy(name: string, opts?: {
        path?: string;
        iface?: string;
    }): Promise<DBusProxy>;
    /**
     * Whether `name` has an owner, kept current; `false` until known.
     *
     * @param {string} name
     * @returns {State}
     */
    watch_name(name: string): State$2;
    /**
     * The tree of the ObjectManager at `path` of `name`, kept current: `{ [path]: { [iface]:
     * { [property]: value } } }`, or what the jq program `pick` makes of it; `null` until known.
     * A pick that fails is reported, and the tree keeps its last value.
     *
     * @param {string} name
     * @param {string} path
     * @param {{ pick?: string }} [opts]
     * @returns {State}
     */
    objects(name: string, path: string, opts?: {
        pick?: string;
    }): State$2;
}
/** `bar.dbus.system` and `bar.dbus.session`. */
declare const dbus: Readonly<{
    system: Readonly<Bus>;
    session: Readonly<Bus>;
}>;

type ExecResult = {
    stdout: string;
    /**
     * the exit status, or 128 + the signal that ended it; 127 when the
     * program wasn't found
     */
    status: number;
    /**
     * its last 4 KB, in whole lines (it's logged too)
     */
    stderr: string;
    /**
     * the `pick` program's result
     */
    picked?: unknown;
};
/**
 * @typedef {object} ExecResult
 * @property {string} stdout
 * @property {number} status the exit status, or 128 + the signal that ended it; 127 when the
 *   program wasn't found
 * @property {string} stderr its last 4 KB, in whole lines (it's logged too)
 * @property {unknown} [picked] the `pick` program's result
 */
/** A command that exited with a status other than 0, under `check`. */
declare class ExecError extends Error {
    result: ExecResult;
    /** A short text to show: stderr's last line, else the status. */
    reason: string;
    /**
     * @param {string[]} cmd
     * @param {ExecResult} result
     */
    constructor(cmd: string[], result: ExecResult);
}
/**
 * `bar.exec(cmd, { env, timeout, check, pick })`: `{ stdout, status }`. A status other than 0
 * rejects with an `ExecError` unless `check: false`; `pick` is a jq program run on stdout as JSON,
 * its result in `picked`.
 *
 * @param {string[]} cmd no shell: `['sh', '-c', '...']` when one is wanted
 * @param {{ env?: Record<string, string>, timeout?: number | string, check?: boolean,
 *   pick?: string }} [opts]
 * @returns {Promise<ExecResult>}
 */
declare function exec(cmd: string[], opts?: {
    env?: Record<string, string>;
    timeout?: number | string;
    check?: boolean;
    pick?: string;
}): Promise<ExecResult>;
declare namespace exec {
    var json: (cmd: string[], opts?: {
        env?: Record<string, string>;
        timeout?: number | string;
        pick?: string;
    }) => Promise<unknown>;
}

type RequestOptions = {
    /**
     * `'GET'` by default
     */
    method?: string;
    /**
     * added to the URL; arrays repeat the key, `null`
     * and `undefined` are left out
     */
    query?: Record<string, unknown>;
    headers?: Record<string, string>;
    body?: string;
    /**
     * sent as the body, as JSON
     */
    json?: unknown;
    /**
     * 10 s by default
     */
    timeout?: number | string;
    /**
     * whether a status outside 200–299 rejects; `true` by default
     */
    check?: boolean;
    /**
     * a jq program run on a 2xx body; its result is `picked`
     */
    pick?: string;
};
/**
 * @typedef {object} RequestOptions What a request takes: headers, a body, a timeout, caching and a
 *   `pick` program.
 * @property {string} [method] `'GET'` by default
 * @property {Record<string, unknown>} [query] added to the URL; arrays repeat the key, `null`
 *   and `undefined` are left out
 * @property {Record<string, string>} [headers]
 * @property {string} [body]
 * @property {unknown} [json] sent as the body, as JSON
 * @property {number | string} [timeout] 10 s by default
 * @property {boolean} [check] whether a status outside 200–299 rejects; `true` by default
 * @property {string} [pick] a jq program run on a 2xx body; its result is `picked`
 */
/** A response: `json` parses `text` when first read. */
declare class HttpResponse {
    #private;
    status: number;
    reason: string;
    ok: boolean;
    /** Lower-case names. */
    headers: Record<string, string>;
    /** Empty when `pick` took the body. */
    text: string;
    /** @type {unknown} the `pick` program's result */
    picked: unknown;
    /**
     * @param {{ status: number, reason: string, headers: Record<string, string>, text: string }} r
     */
    constructor({ status, reason, headers, text }: {
        status: number;
        reason: string;
        headers: Record<string, string>;
        text: string;
    });
    get json(): unknown;
}
/** A status outside 200–299, under `check`. */
declare class HttpError extends Error {
    status: number;
    response: HttpResponse;
    /** A short text to show: `'404 Not Found'`. */
    reason: string;
    /**
     * @param {string} method
     * @param {string} url
     * @param {HttpResponse} response
     */
    constructor(method: string, url: string, response: HttpResponse);
}
/**
 * `bar.http.request(url, options)`: a response for any status, or a rejection: `HttpError` for a
 * status outside 200–299 unless `check: false`, an error for a timeout or a failed connection.
 *
 * @param {string} url
 * @param {RequestOptions} [opts]
 * @returns {Promise<HttpResponse>}
 */
declare function request(url: string, opts?: RequestOptions): Promise<HttpResponse>;
/**
 * `bar.http.json(url, options)`: the body parsed as JSON, or `pick`'s result. Rejects as
 * `request` does with `check`, and when the body isn't JSON.
 *
 * @param {string} url
 * @param {Omit<RequestOptions, 'check'>} [opts]
 * @returns {Promise<unknown>}
 */
declare function json(url: string, opts?: Omit<RequestOptions, 'check'>): Promise<unknown>;
/**
 * `bar.http.text(url, options)`: the body as text. Rejects as `request` does with `check`.
 *
 * @param {string} url
 * @param {Omit<RequestOptions, 'check' | 'pick'>} [opts]
 * @returns {Promise<string>}
 */
declare function text(url: string, opts?: Omit<RequestOptions, 'check' | 'pick'>): Promise<string>;
/** `bar.http.get(url, opts)`: a GET; resolves with the response, or rejects past `timeout`. */
declare const get: (url: string, opts?: RequestOptions) => Promise<HttpResponse>;
/** `bar.http.post(url, opts)`: a POST; send a body with `opts.body` or `opts.json`. */
declare const post: (url: string, opts?: RequestOptions) => Promise<HttpResponse>;
/** `bar.http.put(url, opts)`: a PUT. */
declare const put: (url: string, opts?: RequestOptions) => Promise<HttpResponse>;
/** `bar.http.patch(url, opts)`: a PATCH. */
declare const patch: (url: string, opts?: RequestOptions) => Promise<HttpResponse>;
/** `bar.http.delete(url, opts)`: a DELETE. */
declare const delete_: (url: string, opts?: RequestOptions) => Promise<HttpResponse>;

type http_d_HttpError = HttpError;
declare const http_d_HttpError: typeof HttpError;
type http_d_HttpResponse = HttpResponse;
declare const http_d_HttpResponse: typeof HttpResponse;
type http_d_RequestOptions = RequestOptions;
declare const http_d_get: typeof get;
declare const http_d_json: typeof json;
declare const http_d_patch: typeof patch;
declare const http_d_post: typeof post;
declare const http_d_put: typeof put;
declare const http_d_request: typeof request;
declare const http_d_text: typeof text;
declare namespace http_d {
  export { http_d_HttpError as HttpError, http_d_HttpResponse as HttpResponse, delete_ as delete, http_d_get as get, http_d_json as json, http_d_patch as patch, http_d_post as post, http_d_put as put, http_d_request as request, http_d_text as text };
  export type { http_d_RequestOptions as RequestOptions };
}

/**
 * Registers `fn` for `lunebar msg call <name>`. Its arguments are strings as typed (any JSON value
 * over the raw socket); its return value, awaited if a Promise, is the reply. A throw or rejection
 * becomes the command's error. One handler per name: register at a module's top level.
 *
 * @param {string} name snake_case
 * @param {(...args: any[]) => unknown} fn may be async or a generator
 */
declare function on(name: string, fn: (...args: any[]) => unknown): void;

declare const ipc_d_on: typeof on;
declare namespace ipc_d {
  export {
    ipc_d_on as on,
  };
}

/**
 * `bar.read(path, { format, pick })`: `null` when the file doesn't exist.
 *
 * @param {string} path absolute, `~/...`, or relative to the config folder
 * @param {{ format?: 'text' | 'lines' | 'json', pick?: string }} [opts] `pick` (a jq program)
 *   needs `format: 'json'`
 * @returns {Promise<unknown>}
 */
declare function read(path: string, opts?: {
    format?: 'text' | 'lines' | 'json';
    pick?: string;
}): Promise<unknown>;

/**
 * `name`'s secret; `null` when neither the keyring nor `secrets/<name>` has it. Rejects when the
 * keyring fails with no file to fall back on, or the file is readable by others.
 *
 * @param {string} name one path component, such as `'gh_token'`
 * @returns {Promise<string | null>}
 */
declare function secret(name: string): Promise<string | null>;

type Socket = {
    connected: State$2;
    /**
     * an object is sent as JSON; a newline is added
     */
    send: (msg: unknown) => void;
    close: () => void;
};
type Process = {
    running: State$2;
    /**
     * to its stdin, as it is
     */
    write: (text: string) => void;
    /**
     * kills it (SIGTERM) and stops any restart
     */
    close: () => void;
};
/**
 * What `bar.socket` returns, and its callbacks get last.
 *
 * @typedef {object} Socket
 * @property {State} connected
 * @property {(msg: unknown) => void} send an object is sent as JSON; a newline is added
 * @property {() => void} close
 */
/**
 * What `bar.process` returns, and its callbacks get last.
 *
 * @typedef {object} Process
 * @property {State} running
 * @property {(text: string) => void} write to its stdin, as it is
 * @property {() => void} close kills it (SIGTERM) and stops any restart
 */
/**
 * `bar.socket(path, { framing, on_open, on_message, on_close })`: a Unix socket client that
 * reconnects with backoff. `framing: 'json'` parses each line as JSON.
 *
 * @param {string} path
 * @param {{ framing?: 'lines' | 'json', on_open?: (sock: Socket) => unknown,
 *   on_message?: (msg: any, sock: Socket) => unknown, on_close?: (sock: Socket) => unknown }}
 *   [opts] the callbacks may be generators
 * @returns {Socket}
 */
declare function socket(path: string, opts?: {
    framing?: 'lines' | 'json';
    on_open?: (sock: Socket) => unknown;
    on_message?: (msg: any, sock: Socket) => unknown;
    on_close?: (sock: Socket) => unknown;
}): Socket;
/**
 * `bar.spawn(cmd)`: starts a program detached from the bar, such as an app launched from a click.
 * Never waited on and not stopped with its owner; its output is dropped.
 *
 * @param {string[]} cmd no shell: `['sh', '-c', '...']` when one is wanted
 */
declare function spawn(cmd: string[]): void;
/**
 * `bar.process(cmd, { env, framing, on_message, on_exit, restart })`: a long-running child whose
 * stdout arrives line by line; killed (SIGTERM) by `close()` or with its owner. `restart: true`
 * starts it again with backoff when it exits.
 *
 * @param {string[]} cmd no shell: `['sh', '-c', '...']` when one is wanted
 * @param {{ env?: Record<string, string>, framing?: 'lines' | 'json',
 *   on_message?: (msg: any, p: Process) => unknown,
 *   on_exit?: (status: number, p: Process) => unknown,
 *   restart?: boolean }} [opts] the callbacks may be generators; `on_exit` gets the exit status
 *   (128 + the signal when killed by one)
 * @returns {Process}
 */
declare function process(cmd: string[], opts?: {
    env?: Record<string, string>;
    framing?: 'lines' | 'json';
    on_message?: (msg: any, p: Process) => unknown;
    on_exit?: (status: number, p: Process) => unknown;
    restart?: boolean;
}): Process;

/**
 * `bar.watch.file(path, { format, pick })`: `null` while the file doesn't exist.
 *
 * @param {string} path absolute, `~/...`, or relative to the config folder
 * @param {{ format?: 'text' | 'lines' | 'json', pick?: string }} [opts] `pick` (a jq program)
 *   needs `format: 'json'`
 */
declare function file(path: string, opts?: {
    format?: 'text' | 'lines' | 'json';
    pick?: string;
}): Source$1<any>;

declare const watch_d_file: typeof file;
declare namespace watch_d {
  export {
    watch_d_file as file,
  };
}

type State$1 = State$2;
type WebSocket$1 = {
    connected: State$1;
    /**
     * an object is sent as JSON
     */
    send: (msg: unknown) => void;
    /**
     * the first reply with its id, reduced by `pick` (a jq program) if given
     */
    request: (msg: Record<string, unknown>, opts?: {
        timeout?: number | string;
        pick?: string;
    }) => Promise<any>;
    /**
     * with `pick`, `fn` gets what the
     * program makes of each message, and none that make nothing; `ready` is the first reply as sent
     */
    subscribe: (msg: Record<string, unknown>, fn: (reply: any) => unknown, opts?: {
        pick?: string;
    }) => Subscription$1;
    /**
     * the first message `match` accepts, which goes nowhere else
     */
    wait: (match: (msg: any) => unknown, opts?: {
        timeout?: number | string;
    }) => Promise<any>;
    close: () => void;
};
type Subscription$1 = {
    /**
     * the first reply; rejects with AbortError if closed first
     */
    ready: Promise<any>;
    close: () => void;
};
/**
 * @typedef {import('../reactive/owner.js').Owner} Owner
 * @typedef {import('../reactive/signal.js').State} State
 */
/**
 * @typedef {object} WebSocket What `bar.ws` returns, and its callbacks get last.
 * @property {State} connected
 * @property {(msg: unknown) => void} send an object is sent as JSON
 * @property {(msg: Record<string, unknown>, opts?: { timeout?: number | string, pick?: string }) =>
 *   Promise<any>} request the first reply with its id, reduced by `pick` (a jq program) if given
 * @property {(msg: Record<string, unknown>, fn: (reply: any) => unknown,
 *   opts?: { pick?: string }) => Subscription} subscribe with `pick`, `fn` gets what the
 *   program makes of each message, and none that make nothing; `ready` is the first reply as sent
 * @property {(match: (msg: any) => unknown, opts?: { timeout?: number | string }) =>
 *   Promise<any>} wait the first message `match` accepts, which goes nowhere else
 * @property {() => void} close
 */
/**
 * @typedef {object} Waiter a `wait` for a message
 * @property {(msg: any) => unknown} match
 * @property {(msg: any) => void} resolve
 * @property {(e: Error) => void} reject
 */
/**
 * @typedef {object} Subscription A request sent over a WebSocket: `ready` is its reply and `close`
 *   abandons it.
 * @property {Promise<any>} ready the first reply; rejects with AbortError if closed first
 * @property {() => void} close
 */
/**
 * @typedef {object} Pending a request waiting for its reply
 * @property {(text: string, parsed: Parsed) => void} resolve the reply's text, and it parsed
 * @property {(e: Error) => void} reject
 */
/**
 * @typedef {object} Subscriber
 * @property {Record<string, unknown>} msg as given, without an id
 * @property {(reply: any) => unknown} fn
 * @property {Owner} owner the caller's, which it ends with
 * @property {(parsed: Parsed) => void} first resolves `ready` with the message parsed
 * @property {string | undefined} pick a jq program run on each message before `fn` gets it
 * @property {Error} site where it was subscribed, for a failing `pick`
 * @property {Promise<unknown>} chain the picks so far: they finish in the order they began
 * @property {boolean} closed set by `close`; nothing more goes to `fn`
 */
/**
 * `bar.ws(url, { headers, protocols, request_id, max_message_size, unsubscribe, on_open,
 * on_message, on_close })`.
 *
 * @param {string} url `ws://` or `wss://`
 * @param {{ headers?: Record<string, string>, protocols?: string[], request_id?: string,
 *   max_message_size?: number, unsubscribe?: (id: number) => unknown,
 *   on_open?: (ws: WebSocket) => unknown, on_message?: (msg: any, ws: WebSocket) => unknown,
 *   on_close?: (ws: WebSocket) => unknown }} [opts] the callbacks may be generators;
 *   `max_message_size` is the largest message in bytes (16 MiB); `unsubscribe` gives the message
 *   to send when a subscription with that id closes, which gets a fresh `request_id` of its own
 * @returns {WebSocket}
 */
declare function ws(url: string, opts?: {
    headers?: Record<string, string>;
    protocols?: string[];
    request_id?: string;
    max_message_size?: number;
    unsubscribe?: (id: number) => unknown;
    on_open?: (ws: WebSocket$1) => unknown;
    on_message?: (msg: any, ws: WebSocket$1) => unknown;
    on_close?: (ws: WebSocket$1) => unknown;
}): WebSocket$1;

type Signal$1<T = any> = Signal$3<T>;
type State<T = any> = State$2<T>;
type Derive<T = any> = Derive$1<T>;
type Source<T = any> = Source$1<T>;
type WebSocket = WebSocket$1;
type Subscription = Subscription$1;

type Item = PromiseLike<any> | Generator<unknown, any, any>;
type Given<I> = I extends Generator<unknown, infer R, any> ? R : Awaited<I>;
/**
 * `await bar.all([a, b])`: resolves with every result, in order, once all have; the first
 * rejection rejects it and cancels the rest. Rejects with an AbortError if the caller's owner is
 * disposed first.
 *
 * @template {readonly Item[] | []} L
 * @param {L} list Promises or generators, which run as tasks
 * @returns {Promise<{ -readonly [K in keyof L]: Given<L[K]> }>}
 */
declare function all<L extends readonly Item[] | []>(list: L): Promise<{ -readonly [K in keyof L]: Given<L[K]>; }>;
/**
 * `await bar.race([a, b])`: settles like the first of them to settle, and cancels the others.
 * Rejects with an AbortError if the caller's owner is disposed first; with no items it stays
 * pending until then.
 *
 * @template {readonly Item[] | []} L
 * @param {L} list Promises or generators, which run as tasks
 * @returns {Promise<Given<L[number]>>}
 */
declare function race<L extends readonly Item[] | []>(list: L): Promise<Given<L[number]>>;

/**
 * `bar.effect(fn)`: runs `fn` now and whenever what it read changes; returns a function that stops
 * it. `fn` may be a generator or `async` function.
 *
 * @param {() => unknown} fn
 */
declare function effect(fn: () => unknown): () => void;

type Parse = 'text' | 'json' | 'lines' | 'number' | ((text: string) => unknown);

/**
 * `bar.follow(cmd, { init, parse, linger })`: each stdout line, parsed, is the signal's value. A
 * line that doesn't parse is reported and skipped.
 *
 * @param {string[]} cmd
 * @param {{ init?: unknown, parse?: import('../validate/parse.js').Parse, linger?: number | string }}
 *   [opts] `linger`: seconds it keeps running after the last reader goes
 */
declare function follow(cmd: string[], opts?: {
    init?: unknown;
    parse?: Parse;
    linger?: number | string;
}): Source$1<any>;

/**
 * `bar.poll(every, fn, { init, align, linger })`, or `bar.poll(every, cmd, { ..., parse, pick })`:
 * a command's stdout, parsed (`parse`) or reduced by jq (`pick`).
 *
 * @param {number | string} every
 * @param {(() => unknown) | string[]} fn
 * @param {{ init?: any, align?: boolean, linger?: number | string,
 *   parse?: import('../validate/parse.js').Parse, pick?: string }} [opts]
 */
declare function poll(every: number | string, fn: (() => unknown) | string[], opts?: {
    init?: any;
    align?: boolean;
    linger?: number | string;
    parse?: Parse;
    pick?: string;
}): AsyncDerive<any>;

/**
 * `await bar.sleep(s)`: resolves after `s`; rejects with an AbortError when its owner is disposed
 * first.
 *
 * @param {number | string} duration
 * @returns {Promise<void>}
 */
declare function sleep(duration: number | string): Promise<void>;
/**
 * `bar.after(s, fn)`: runs `fn` once after `s`, unless its owner is disposed first. Returns a
 * function that cancels it.
 *
 * @param {number | string} duration
 * @param {() => unknown} fn may be a generator
 */
declare function after(duration: number | string, fn: () => unknown): () => void;
/**
 * `bar.every(s, fn)`: runs `fn` every `s` until its owner is disposed. Returns a function that
 * stops it.
 *
 * @param {number | string} duration
 * @param {() => unknown} fn may be a generator
 */
declare function every(duration: number | string, fn: () => unknown): () => void;

/**
 * A signal of one feed, made by `feed.state(init)`: pending until the feed's `ready()`, which
 * gives it `init` if the feed hasn't set it by then. Reading it counts as reading the feed.
 *
 * @template [T=any]
 * @extends {State<T>}
 */
declare class FeedState<T = any> extends State$2<T> {
    #private;
    get(): T;
    peek(): T;
    /** @param {(value: T) => T} fn */
    update(fn: (value: T) => T): void;
    toggle(): void;
}
/** What `feed(name, start)` returns: the work, and the signals it fills. */
declare class Feed {
    #private;
    /**
     * A signal the feed fills: `start` sets it, readers keep the feed running.
     *
     * @template T
     * @param {T} init its value once `ready()` is called without it being set
     * @returns {FeedState<T>}
     */
    state<T>(init: T): FeedState<T>;
    /**
     * Runs the feed for one linger period, resolving at its `ready()`: for a method that needs
     * the connection.
     *
     * @returns {Promise<void>}
     */
    use(): Promise<void>;
}
type ReadOnlyFeedStates<T> = {
    [K in keyof T]: T[K] extends FeedState<infer U> ? Signal$3<U> : T[K];
};
/**
 * `T` with each `feed.state` field a read-only signal, as readers see it.
 *
 * @template T
 * @typedef {{ [K in keyof T]: T[K] extends FeedState<infer U> ? import('../reactive/signal.js').Signal<U> : T[K] }} ReadOnlyFeedStates
 */
/**
 * `bar.service(name, setup)`: the service `setup` returns, plus `available`.
 *
 * @template {Record<string, unknown>} T
 * @param {string} name unique, `snake_case`
 * @param {(tools: { available: State<boolean>, options: import('../reactive/signal.js').Signal<Record<string, unknown>>, feed: (name: string, start: (feed: { ready: () => void }) => unknown, opts?: { linger?: number | string }) => Feed, family: typeof family }) => T} setup
 * `options` holds the config's `services.<name>`, `{}` until it's loaded
 * @returns {Readonly<ReadOnlyFeedStates<T> & { available: State<boolean> }>}
 */
declare function service<T extends Record<string, unknown>>(name: string, setup: (tools: {
    available: State$2<boolean>;
    options: Signal$3<Record<string, unknown>>;
    feed: (name: string, start: (feed: {
        ready: () => void;
    }) => unknown, opts?: {
        linger?: number | string;
    }) => Feed;
    family: typeof family;
}) => T): Readonly<ReadOnlyFeedStates<T> & {
    available: State$2<boolean>;
}>;

type Can = {
    /**
     * open a panel: the daemon's, or Lunebar's centre where it has none
     */
    panel: boolean;
    dnd: boolean;
    /**
     * list its notifications, for Lunebar's centre
     */
    history: boolean;
    /**
     * `dismiss(id)` and `clear()`
     */
    dismiss: boolean;
    /**
     * `invoke(id, key)` on a shown notification
     */
    actions: boolean;
};
type Entry = {
    /**
     * the daemon's
     */
    id: number;
    app: string;
    /**
     * an icon name or a path
     */
    app_icon: string | null;
    summary: string;
    body: string;
    /**
     * Unix seconds; null when unknown
     */
    time: number | null;
    urgency: 'low' | 'normal' | 'critical';
    actions: {
        key: string;
        label: string;
    }[];
    /**
     * shown by the daemon now; only its actions can be invoked
     */
    live: boolean;
};

// Generated from contract/services.json by tools/schema/services.py. Do not edit by hand.



/** `kind` is the port's type (`'headphones'`, `'speaker'`, `'hdmi'`, ...) or `null` */
interface AudioPort {
    id: string;
    name: string;
    available: boolean;
    kind: string | null;
}

type BatteryState =
    | 'charging'
    | 'discharging'
    | 'full'
    | 'not_charging'
    | 'empty'
    | 'unknown';

type SensorKind = 'temperature' | 'fan' | 'voltage' | 'current' | 'power';

type LinkKind = 'wifi' | 'ethernet' | 'vpn' | 'other';

/** one entry of a tray item's menu, a plain object */
interface TrayMenuEntry {
    id: number;
    /** mnemonic underscores taken out */
    label: string;
    /** a theme icon name or a file */
    icon: string | null;
    enabled: boolean;
    separator: boolean;
    toggle: 'check' | 'radio' | null;
    checked: boolean;
    /** it opens a submenu; its `children` may come only from `item.menu(entry.id)` */
    submenu: boolean;
    children: TrayMenuEntry[];
}

/** what a player lets a client do */
interface MediaCan {
    play: boolean;
    pause: boolean;
    next: boolean;
    previous: boolean;
    seek: boolean;
    /** brings its window forward */
    raise: boolean;
}

/** a live item of `svc.compositor.workspaces` */
interface Workspace {
    /** the compositor's id */
    id: string;
    /** 1-based position on its output */
    index: Signal$3<number>;
    /** `null` when unnamed */
    name: Signal$3<string | null>;
    /** the output's connector name, or `null` */
    output: Signal$3<string | null>;
    /** shown on its output */
    active: Signal$3<boolean>;
    focused: Signal$3<boolean>;
    urgent: Signal$3<boolean>;
    focus: () => void;
}

/** a live item of `svc.compositor.windows` */
interface Window {
    id: string;
    title: Signal$3<string>;
    app_id: Signal$3<string>;
    /** the workspace's id, or `null` where the backend can't tell */
    workspace: Signal$3<string | null>;
    /** the output's connector name, or `null` */
    output: Signal$3<string | null>;
    focused: Signal$3<boolean>;
    urgent: Signal$3<boolean>;
    floating: Signal$3<boolean>;
    fullscreen: Signal$3<boolean>;
    /** in a scrolling layout, else `null` */
    column: Signal$3<number | null>;
    focus: () => void;
    close: () => void;
    move_to: (workspace_id: string) => void;
}

interface CompositorService {
    available: true;
    /** 'hyprland', 'niri', 'generic', ...: for compositor-specific commands only */
    name: string;
    /** by output, then index */
    workspaces: Signal$3<Workspace[]>;
    windows: Signal$3<Window[]>;
    focused_workspace: Signal$3<Workspace | null>;
    focused_window: Signal$3<Window | null>;
    keyboard_layout: Signal$3<string | null>;
    keyboard_layouts: Signal$3<string[]>;
    /** the binding mode or submap's name, `null` in the default one */
    mode: Signal$3<string | null>;
    overview: Signal$3<boolean>;
    focus_workspace: (id: string) => void;
    set_keyboard_layout_index: (index: number) => void;
    next_keyboard_layout: () => void;
    toggle_overview: () => void;
    power_off_monitors: () => void;
    quit: () => void;
}

/** a live item of `svc.audio.sinks` or `.sources` */
interface AudioDevice {
    /** the Pulse name */
    id: string;
    /** its description */
    name: Signal$3<string>;
    /** the server's nickname for it, else `name`; a custom `source` may leave it out */
    short_name?: Signal$3<string>;
    /** an icon name, or `null` */
    icon: Signal$3<string | null>;
    /**
     * 'headphone', 'headset', 'speaker', 'tv', ..., or `null`; a custom `source` may leave it out
     */
    form_factor?: Signal$3<string | null>;
    /** percent; `null` without channels */
    volume: Writable$1<number | null>;
    muted: Writable$1<boolean>;
    default: Signal$3<boolean>;
    ports: Signal$3<AudioPort[]>;
    /** the active port's id, or `null` */
    port: Writable$1<string | null>;
    make_default: () => void;
}

/** a live item of `svc.audio.streams` or `.recordings` */
interface AudioStream {
    id: number;
    /** the application's name, or `null` */
    app: Signal$3<string | null>;
    /** for `bar.icon.app`, or `null` */
    app_id: Signal$3<string | null>;
    /** the media's name, or `null` */
    title: Signal$3<string | null>;
    volume: Writable$1<number | null>;
    muted: Writable$1<boolean>;
    /** the sink's or source's id */
    device: Signal$3<string | null>;
    move_to: (device_id: string) => void;
}

interface AudioService {
    /** the audio server answers */
    available: Signal$3<boolean>;
    /** by name */
    sinks: Signal$3<AudioDevice[]>;
    /** monitors left out */
    sources: Signal$3<AudioDevice[]>;
    /** the default output */
    sink: Signal$3<AudioDevice | null>;
    /** the default input */
    source: Signal$3<AudioDevice | null>;
    /** the default output's level */
    volume: Writable$1<number | null>;
    muted: Writable$1<boolean>;
    /** the default input's level */
    mic_volume: Writable$1<number | null>;
    mic_muted: Writable$1<boolean>;
    /** apps playing */
    streams: Signal$3<AudioStream[]>;
    /** apps recording */
    recordings: Signal$3<AudioStream[]>;
    /** the highest level a write sets: `services.audio.max_volume` */
    max_volume: Signal$3<number>;
}

/** a live item of `svc.battery.devices` */
interface Battery {
    /** UPower's D-Bus path */
    id: string;
    /** its model, or `null` */
    name: Signal$3<string | null>;
    /** 'battery' (a laptop's), 'mouse', 'keyboard', 'headset', ... */
    kind: Signal$3<string>;
    percent: Signal$3<number | null>;
    state: Signal$3<BatteryState>;
    /** UPower's icon name, or `null` */
    icon: Signal$3<string | null>;
}

interface BatteryService {
    /** UPower's display device is a present laptop battery */
    available: Signal$3<boolean>;
    /** `null` without one */
    percent: Signal$3<number | null>;
    /** `null` without one */
    state: Signal$3<BatteryState | null>;
    /** running on the battery, AC unplugged */
    on_battery: Signal$3<boolean>;
    /** seconds; `null` when UPower doesn't know */
    time_to_empty: Signal$3<number | null>;
    /** seconds; `null` when UPower doesn't know */
    time_to_full: Signal$3<number | null>;
    /** watts; `null` when UPower doesn't know */
    rate: Signal$3<number | null>;
    /** laptop batteries first, then by kind; listed while UPower runs, laptop battery or not */
    devices: Signal$3<Battery[]>;
}

/** a live item of `svc.bluetooth.devices` */
interface BluetoothDevice {
    /** its address, `'AA:BB:CC:DD:EE:FF'` */
    id: string;
    /** its alias: the name given it, else its own */
    name: Signal$3<string>;
    /** BlueZ's icon name, such as `'audio-headset'` */
    icon: Signal$3<string | null>;
    paired: Signal$3<boolean>;
    /** may connect on its own */
    trusted: Writable$1<boolean>;
    connected: Signal$3<boolean>;
    /** a connect, disconnect or pair from the bar is under way */
    busy: Signal$3<boolean>;
    /** percent, where the device reports it */
    battery: Signal$3<number | null>;
    /** resolves once connected */
    connect_device: () => Promise<void>;
    disconnect_device: () => Promise<void>;
    /** pairs and trusts it; a code to confirm needs an agent (such as blueman's) running */
    pair: () => Promise<void>;
    /** removes it and its pairing */
    forget: () => Promise<void>;
}

interface BluetoothService {
    /** there is an adapter */
    available: Signal$3<boolean>;
    /** the adapter is on */
    powered: Writable$1<boolean>;
    /** the adapter is scanning, for whoever asked */
    discovering: Signal$3<boolean>;
    /**
     * paired, connected, and named ones a scan found: connected first, then paired, then by name
     */
    devices: Signal$3<BluetoothDevice[]>;
    /** scans while the adapter is on, until the current owner goes */
    hold: (intent: 'discovery') => void;
}

/** a live item of `svc.brightness.displays` */
interface BrightnessDisplay {
    /** 'backlight:<name>' or 'ddc:<bus>' */
    id: string;
    /** 'Built-in display', or the monitor's model */
    name: Signal$3<string>;
    kind: Signal$3<'backlight' | 'ddc'>;
    /** 0–100; `null` until a monitor's first read */
    level: Writable$1<number | null>;
    /** the connector it shows on, or `null` */
    output: Signal$3<string | null>;
}

interface BrightnessService {
    /** there is a display to set */
    available: Signal$3<boolean>;
    /** the first display's: the backlight, else the first monitor */
    level: Writable$1<number | null>;
    /** backlights first, then monitors by bus */
    displays: Signal$3<BrightnessDisplay[]>;
    /** reads DDC/CI monitors every 2 s rather than 30 s until the current owner goes */
    hold: (intent: 'live') => void;
}

/** pending until the first answer */
interface LocationService {
    /** `false`: no source knows where the machine is */
    available: Signal$3<boolean>;
    /** degrees; `null` without a location */
    latitude: Signal$3<number | null>;
    /** degrees; `null` without a location */
    longitude: Signal$3<number | null>;
    /** metres; `null` for the time zone's */
    accuracy: Signal$3<number | null>;
    /** 'time_zone' is its principal city; `null` without one */
    source: Signal$3<'geoclue' | 'time_zone' | null>;
}

/** a live item of `svc.media.players`: an MPRIS player */
interface MediaPlayer {
    /** its bus name */
    id: string;
    /** its own name for itself (`'Spotify'`) */
    name: Signal$3<string>;
    /** its desktop entry, for `bar.icon.app` */
    app_id: Signal$3<string | null>;
    status: Signal$3<'playing' | 'paused' | 'stopped'>;
    title: Signal$3<string | null>;
    /** the artists, joined */
    artist: Signal$3<string | null>;
    album: Signal$3<string | null>;
    /** a `file://` or `https://` URL, for `w.image` */
    art_url: Signal$3<string | null>;
    /** seconds; `null` for a stream with no end */
    length: Signal$3<number | null>;
    /** percent; `null` when the player has none */
    volume: Writable$1<number | null>;
    /** `null` when the player can't */
    shuffle: Writable$1<boolean | null>;
    /** `null` when the player can't */
    repeat: Writable$1<'none' | 'track' | 'playlist' | null>;
    /** the playback speed, 1 for normal */
    rate: Signal$3<number>;
    can: Signal$3<MediaCan>;
    play: () => void;
    pause: () => void;
    play_pause: () => void;
    stop: () => void;
    next: () => void;
    previous: () => void;
    raise: () => void;
}

interface MediaService {
    /** the session bus answers */
    available: Signal$3<boolean>;
    /** by name */
    players: Signal$3<MediaPlayer[]>;
    /** the one that started playing last, kept while it plays or nothing else does */
    player: Signal$3<MediaPlayer | null>;
    /**
     * seconds into the current player's track, counted on while it plays; `null` until read.
     * Setting it seeks
     */
    position: Writable$1<number | null>;
    /** controls act on the current player */
    play: () => void;
    pause: () => void;
    play_pause: () => void;
    stop: () => void;
    next: () => void;
    previous: () => void;
    raise: () => void;
}

interface PowerService {
    /** logind runs */
    available: Signal$3<boolean>;
    /** 'power-saver', 'balanced', 'performance'; `null` without power-profiles-daemon */
    profile: Writable$1<string | null>;
    /** the profiles offered, saver to performance */
    profiles: Signal$3<string[]>;
    /** why performance is held back, or `null` */
    degraded: Signal$3<string | null>;
    /** what logind allows */
    can: Signal$3<{ suspend: boolean; hibernate: boolean; reboot: boolean; power_off: boolean }>;
    /** the session is kept from idling (needs `bar.caps.stay_awake`) */
    stay_awake: Writable$1<boolean>;
    /** locks the session (its locker answers logind) */
    lock: () => Promise<void>;
    suspend: () => Promise<void>;
    hibernate: () => Promise<void>;
    reboot: () => Promise<void>;
    power_off: () => Promise<void>;
}

/** a live item of `svc.network.links`: an active connection */
interface NetworkLink {
    /** its D-Bus path */
    id: string;
    kind: Signal$3<LinkKind>;
    /** the profile's name (for Wi-Fi, usually the SSID) */
    name: Signal$3<string>;
    /** its interface, or `null` */
    device: Signal$3<string | null>;
    /** Wi-Fi signal percent; `null` otherwise */
    strength: Signal$3<number | null>;
    /** CIDRs */
    addresses: Signal$3<string[]>;
    gateway: Signal$3<string | null>;
    dns: Signal$3<string[]>;
    /** the device's MAC, or `null` */
    hw_address: Signal$3<string | null>;
    deactivate: () => Promise<void>;
}

/** a live item of `svc.network.networks` */
interface WifiNetwork {
    /** the SSID */
    id: string;
    ssid: Signal$3<string>;
    /** percent */
    strength: Signal$3<number | null>;
    security: Signal$3<'open' | 'wep' | 'wpa2' | 'wpa3' | 'enterprise'>;
    /** GHz */
    band: Signal$3<'2.4' | '5' | '6' | null>;
    active: Signal$3<boolean>;
    /** a saved profile exists */
    known: Signal$3<boolean>;
    /** resolves once connected; rejects with the reason ("needs a password", "couldn't connect") */
    join: (opts?: { password?: string }) => Promise<void>;
    /** deletes its saved profiles, disconnecting it if connected; rejects "not saved" */
    forget: () => Promise<void>;
}

/** a live item of `svc.network.connections` */
interface NetworkProfile {
    /** its UUID */
    id: string;
    name: Signal$3<string>;
    kind: Signal$3<LinkKind>;
    active: Signal$3<boolean>;
    /** resolves once up */
    activate: () => Promise<void>;
    deactivate: () => Promise<void>;
}

interface NetworkService {
    /** NetworkManager runs */
    available: Signal$3<boolean>;
    state: Signal$3<'connected' | 'connecting' | 'disconnected' | 'asleep'>;
    connectivity: Signal$3<'full' | 'limited' | 'portal' | 'none' | 'unknown'>;
    /** the primary first */
    links: Signal$3<NetworkLink[]>;
    /** the link carrying the default route */
    primary: Signal$3<NetworkLink | null>;
    has_wifi: Signal$3<boolean>;
    /** the Wi-Fi radio */
    wifi_enabled: Writable$1<boolean>;
    /** the saved profiles, by name */
    connections: Signal$3<NetworkProfile[]>;
    /** scanned while read: active first, then by strength */
    networks: Signal$3<WifiNetwork[]>;
    /** the primary link's bytes per second, counted while read; `null` until counted */
    rx_rate: Signal$3<number | null>;
    tx_rate: Signal$3<number | null>;
    /** resolves when the results are in */
    scan: () => Promise<void>;
}

/** a live item of `svc.sensors.readings` */
interface SensorReading {
    /** `<chip>/<input>`: `k10temp/temp1`; `nvme@nvme1/temp1` when two chips share a name */
    id: string;
    /** the driver's name: `k10temp`, `amdgpu`, `nvme` */
    chip: Signal$3<string>;
    /** the driver's label (`Tctl`), else the input (`temp1`) */
    label: Signal$3<string>;
    kind: Signal$3<SensorKind>;
    /** °C, rpm, V, A or W */
    value: Signal$3<number>;
    /** the driver's maximum (a power's cap); `null` when unset */
    high: Signal$3<number | null>;
    /** where the hardware shuts down or throttles; `null` when unset */
    critical: Signal$3<number | null>;
}

/** the hardware's own sensors, from hwmon */
interface SensorsService {
    /** any reading at all */
    available: Signal$3<boolean>;
    /** chips by name, each chip's by kind then number */
    readings: Signal$3<SensorReading[]>;
    /**
     * the CPU's temperature reading: `services.sensors.temperature`'s, else the first known CPU
     * driver's
     */
    cpu: Signal$3<SensorReading | null>;
    /** `cpu`'s value, °C */
    temperature: Signal$3<number | null>;
}

/** a live record: each key a signal; bytes, `null` until read */
interface SystemMemory {
    total: Signal$3<number | null>;
    /** what isn't available */
    used: Signal$3<number | null>;
    /** what programs can still have, cache included */
    available: Signal$3<number | null>;
    /** the page cache and buffers */
    cached: Signal$3<number | null>;
    /** `used` of `total`, 0–100 */
    percent: Signal$3<number | null>;
}

/** a live record: each key a signal; bytes, `null` until read */
interface SystemSwap {
    /** 0 without swap */
    total: Signal$3<number | null>;
    used: Signal$3<number | null>;
    /** `null` without swap */
    percent: Signal$3<number | null>;
}

/** a live item of `svc.system.cores` */
interface SystemCore {
    /** `cpu0`, `cpu1`, ...: the core's number, offline ones skipped */
    id: string;
    /** percent over the last reading */
    usage: Signal$3<number | null>;
    /** Hz; `null` without cpufreq (most VMs) */
    frequency: Signal$3<number | null>;
}

/** a live item of `svc.system.disks`: a mounted block device */
interface SystemDisk {
    /** its mount path */
    id: string;
    mount: Signal$3<string>;
    /** `/dev/nvme0n1p3` */
    device: Signal$3<string>;
    /** `ext4`, `btrfs`, ... */
    fs: Signal$3<string>;
    /** bytes */
    total: Signal$3<number>;
    /** bytes */
    used: Signal$3<number>;
    /** bytes an unprivileged program can still write */
    available: Signal$3<number>;
    /** `used` of what's usable (the root reserve left out) */
    percent: Signal$3<number | null>;
}

/** a live item of `svc.system.processes` */
interface SystemProcess {
    /** its pid */
    id: number;
    /** the kernel's name for it (15 characters at most) */
    name: Signal$3<string>;
    /** percent of one core over the last reading: 200 is two cores */
    cpu: Signal$3<number>;
    /** resident bytes */
    memory: Signal$3<number>;
    /** of the machine's memory */
    memory_percent: Signal$3<number | null>;
}

/** the machine's load, from /proc */
interface SystemService {
    /** /proc/stat could be read */
    available: Signal$3<boolean>;
    /** percent of all cores; `null` until two readings */
    cpu: Signal$3<number | null>;
    /**
     * the last 60 `cpu` readings, oldest first; cleared when reading starts after every feed
     * stopped
     */
    cpu_history: Signal$3<number[]>;
    /** `AMD Ryzen 7 3700X 8-Core Processor`; `null` on ARM, whose kernels name no CPU */
    cpu_model: Signal$3<string | null>;
    /** online cores */
    threads: Signal$3<number | null>;
    memory: SystemMemory;
    swap: SystemSwap;
    /** the 1, 5 and 15 minute load averages */
    load: Signal$3<number[] | null>;
    /** seconds since boot */
    uptime: Signal$3<number | null>;
    /** seconds between readings: `services.system.interval`, else 2 */
    interval: Signal$3<number>;
    /** by number */
    cores: Signal$3<SystemCore[]>;
    /** the cores' average clock, Hz */
    cpu_frequency: Signal$3<number | null>;
    /** by mount path; read every 30 s */
    disks: Signal$3<SystemDisk[]>;
    /** the five busiest on the CPU, most first; scanned only while read */
    processes: Signal$3<SystemProcess[]>;
}

/** a live item of `svc.tray.items`: an app's StatusNotifierItem */
interface TrayItem {
    /** its bus name and object path */
    id: string;
    /** the app's own name for it (SNI's `Id`: `'steam'`) */
    sni_id: Signal$3<string | null>;
    /** its title, else its `sni_id` */
    title: Signal$3<string | null>;
    /** a theme icon name or a file (pixels are written out as PNG files) */
    icon: Signal$3<string | null>;
    status: Signal$3<'active' | 'passive' | 'attention'>;
    /** plain text */
    tooltip: Signal$3<string | null>;
    has_menu: Signal$3<boolean>;
    /** a click should open the menu rather than activate it */
    menu_only: Signal$3<boolean>;
    /**
     * its primary action; `false` when it has none (libappindicator's apps), whose click means the
     * menu
     */
    activate: () => Promise<boolean>;
    secondary_activate: () => void;
    scroll: (dir: 'up' | 'down' | 'left' | 'right') => void;
    /** the entries of its menu, or under the entry `parent`, after letting the app fill them */
    menu: (parent?: number) => Promise<TrayMenuEntry[]>;
    click_menu: (entry_id: number) => void;
}

interface TrayService {
    /** the bar is registered as a StatusNotifierHost */
    available: Signal$3<boolean>;
    /** in order of registration */
    items: Signal$3<TrayItem[]>;
}

interface BuiltinServices {
    compositor: CompositorService;
    audio: AudioService;
    battery: BatteryService;
    bluetooth: BluetoothService;
    brightness: BrightnessService;
    location: LocationService;
    media: MediaService;
    power: PowerService;
    network: NetworkService;
    sensors: SensorsService;
    system: SystemService;
    tray: TrayService;
}

type Signal<T = any> = Signal$3<T>;
type Writable<T = any> = Writable$1<T>;
type NotificationsService = {
    /**
     * a daemon Lunebar supports runs
     */
    available: Signal<boolean>;
    daemon: Signal<'swaync' | 'mako' | 'dunst' | null>;
    /**
     * the notifications the daemon shows or holds back
     */
    count: Signal<number>;
    /**
     * do not disturb
     */
    dnd: Writable<boolean>;
    /**
     * what the daemon lets Lunebar do
     */
    can: Signal<Can>;
    /**
     * newest first; empty without
     * `can.history`
     */
    history: Signal<Entry[]>;
    /**
     * opens or closes the daemon's panel, or Lunebar's centre
     */
    toggle_panel: () => void;
    /**
     * removes one from the daemon (or hides it)
     */
    dismiss: (id: number) => void;
    /**
     * dismisses all
     */
    clear: () => void;
    /**
     * runs a shown notification's action
     */
    invoke: (id: number, key: string) => void;
};
type Services = BuiltinServices & {
    notifications: NotificationsService;
};
/** The built-in services: `svc.compositor`, `svc.audio`, `svc.network`, `svc.battery`, ... */
declare const svc: Readonly<Services>;

type Check$2<T = unknown> = Check$4<T>;
/**
 * @template [T=unknown]
 * @typedef {import('./checks.js').Check<T>} Check
 */
/**
 * A list whose every item passes `item`.
 *
 * @template T
 * @param {Check<T>} item
 * @returns {Check<T[]>}
 */
declare function list_of<T>(item: Check$2<T>): Check$2<T[]>;
/**
 * A plain object whose every value passes `item`.
 *
 * @template T
 * @param {Check<T>} item
 * @returns {Check<Record<string, T>>}
 */
declare function record_of<T>(item: Check$2<T>): Check$2<Record<string, T>>;
/**
 * `null`, `undefined` or what passes `check`.
 *
 * @template T
 * @param {Check<T>} check
 * @returns {Check<T | null | undefined>}
 */
declare function optional<T>(check: Check$2<T>): Check$2<T | null | undefined>;
/** The check vocabulary. */
declare const check: Readonly<{
    any: Check$4<unknown>;
    number: Check$4<number>;
    positive: Check$4<number>;
    positive_duration: Check$4<string | number>;
    boolean: Check$4<boolean>;
    string: Check$4<string>;
    callback: Check$4<(...args: any[]) => unknown>;
    command: Check$4<string[]>;
    icon: Check$3<string | IconRef | null>;
    signal: Check$4<Signal$3<any>>;
    one_of: typeof one_of;
    list_of: typeof list_of;
    record_of: typeof record_of;
    optional: typeof optional;
}>;

/** The mouse button numbers, by the `button` option's names; `none` opens only from handlers. */
declare const BUTTONS: {
    readonly left: 1;
    readonly middle: 2;
    readonly right: 3;
    readonly none: null;
};
type Options = {
    align: 'auto' | 'start' | 'center' | 'end';
    arrow: boolean;
    class: string | Record<string, unknown> | null;
    /**
     * null: the output's height
     */
    max_height: number | null;
    button: keyof typeof BUTTONS;
};
type Handle = {
    close: () => void;
} & Context$1;
type Content = (dd: Handle) => unknown;
/**
 * What the content function is given: this dropdown, and the context a component gets.
 *
 * @typedef {{ close: () => void } & import('./mount.js').Context} Handle
 */
/** @typedef {(dd: Handle) => unknown} Content */
/** A dropdown as a widget's `dropdown` prop holds it: `w.dropdown(content, options)`. */
declare class DropdownSpec {
    #private;
}
/**
 * `w.dropdown(content, options)`: a value for the `dropdown` prop, not a widget.
 *
 * @param {Content | Blueprint} content a widget, or a function building it per open
 * @param {Partial<Options>} [options]
 */
declare function dropdown(content: Content | Blueprint, options?: Partial<Options>): DropdownSpec;

/** The props every primitive takes, by name. */
declare const COMMON_PROPS: {
    name: Prop<string, false>;
    class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
    id: Prop<string, false>;
    tone: Prop<string | null, true>;
    emphasis: Prop<string | null, true>;
    variant: Prop<string | null, true>;
    size: Prop<string | null, true>;
    surface: Prop<string | null, true>;
    visible: Prop<boolean, true>;
    tooltip: Prop<string | number | object | null, true>;
    tooltip_markup: Prop<string | number | null, true>;
    sensitive: Prop<boolean, true>;
    hexpand: Prop<boolean, true>;
    vexpand: Prop<boolean, true>;
    halign: Prop<"center" | "end" | "fill" | "start", true>;
    valign: Prop<"center" | "end" | "fill" | "start", true>;
    span: Prop<number, true>;
    min_width: Prop<number, true>;
    min_height: Prop<number, true>;
    on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
    on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
    on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
    on_scroll: Prop<(...args: any[]) => unknown, false>;
    on_hover: Prop<(...args: any[]) => unknown, false>;
    dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
    status: Prop<StatusProtocol, false>;
};

type Check$1 = Check$4<any>;
type Context = Context$1;
type Child = Child$1;
type Fixed = readonly (string | number)[];
type Spec<C extends readonly Check$1[] = readonly Check$1[], O extends Record<string, Check$1> = Record<string, Check$1>, F extends Fixed = Fixed> = {
    /**
     * the checks of the arguments before the options, in order
     */
    content?: C;
    /**
     * the widget's own options (the record types an
     * inline check's argument)
     */
    options: O & Record<string, Check$1>;
    /**
     * the options, by name, and content, by index, read as they are rather than
     * as a signal or function: a callback, a child, a writable signal
     */
    fixed?: F;
    /**
     * called once per
     * call, under the caller's owner, after the checks: what every mount of it shares (a poll)
     */
    setup?: (content: any[], options: Record<string, any>) => unknown;
    /**
     * called once per mount, under its owner, with what `setup` returned;
     * returns the widget's one root, or null to build nothing (a capability it needs is missing)
     */
    render: (content: any[], options: Record<string, any>, context: Context, shared: any) => Child | null;
};
type Takes<C, Kept extends boolean> = C extends Check$4<infer T> ? (Kept extends true ? T : T | Signal$3<T> | (() => T)) : never;
type DefinedContent<C extends readonly Check$1[], F extends Fixed> = {
    [K in keyof C]?: Takes<C[K], K extends `${Extract<F[number], number>}` ? true : false>;
};
type DefinedOptions<O extends Record<string, Check$1>, F extends Fixed> = {
    [K in keyof O]?: Takes<O[K], K extends F[number] ? true : false>;
} & Omit<Options$1<typeof COMMON_PROPS, []>, keyof O>;
type DefinedWidget<C extends readonly Check$1[], O extends Record<string, Check$1>, F extends Fixed> = (...args: [...DefinedContent<C, F>, DefinedOptions<O, F>?]) => Blueprint;

/**
 * @typedef {import('../lunebar/services/svc.js').BatteryService} BatteryService
 *
 * @typedef {object} Charge the battery's current values, as `format` gets them
 * @property {number | null} percent
 * @property {string | null} state
 * @property {boolean} on_battery
 * @property {number | null} time_to_empty
 * @property {number | null} time_to_full
 * @property {number | null} rate
 */
/** `w.battery({ warning, critical, percent, format, source })`. */
declare const battery: DefinedWidget<[], {
    warning: Check$4<number>;
    critical: Check$4<number>;
    percent: Check$4<boolean>;
    format: Check$4<(...args: any[]) => unknown>;
    source: Check$4<{
        percent: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["warning", "critical", "percent", "format", "source"]>;

/** @param {unknown} v */
declare const command_or_null: (v: unknown) => "a command like ['nm-connection-editor'], or null" | null;

/**
 * @typedef {import('../../lunebar/services/svc.js').BluetoothService} BluetoothService
 * @typedef {import('../../lunebar/services/svc.js').BluetoothDevice} BluetoothDevice
 */
/** `w.bluetooth({ when_off, count, manager, source })`. */
declare const bluetooth: DefinedWidget<[], {
    when_off: Check$4<"hide" | "show">;
    count: Check$4<boolean>;
    manager: typeof command_or_null;
    source: Check$4<{
        devices: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["when_off", "count", "manager", "source"]>;

/**
 * @typedef {import('../lunebar/services/svc.js').BrightnessService} BrightnessService
 * @typedef {import('../lunebar/services/svc.js').BrightnessDisplay} BrightnessDisplay
 *
 * @typedef {object} BrightnessOptions
 * @property {object} [source] a service in place of `svc.brightness`
 */
/** @param {unknown} v */
declare const display_option: (v: unknown) => "'own', 'primary' or a display id" | null;
/** `w.brightness({ display, scroll_step, percent, source })`. */
declare const brightness: DefinedWidget<[], {
    display: typeof display_option;
    scroll_step: Check$4<number>;
    percent: Check$4<boolean>;
    source: Check$4<{
        displays: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["display", "scroll_step", "percent", "source"]>;

/**
 * The clock's `calendar` option: `false`, or the calendar's options but `timezone`.
 *
 * @param {unknown} v
 */
declare function calendar_option(v: unknown): "{ week_numbers, seconds, first_weekday }, or false" | null;

/** @param {unknown} v */
declare const strftime: (v: unknown) => "a strftime format string" | null;
/** @param {unknown} v */
declare function time_zone(v: unknown): "an IANA time zone, such as 'Europe/Berlin'" | null;
/** `w.clock({ format, tooltip_format, timezone, calendar })`. */
declare const clock: DefinedWidget<[], {
    format: typeof strftime;
    tooltip_format: typeof strftime;
    timezone: typeof time_zone;
    calendar: typeof calendar_option;
}, readonly ["format", "tooltip_format", "timezone", "calendar"]>;

/**
 * @typedef {import('../lunebar/services/svc.js').MediaService} MediaService
 * @typedef {import('../lunebar/services/svc.js').MediaPlayer} MediaPlayer
 *
 * @typedef {object} MediaOptions
 * @property {object} [source] a service in place of `svc.media`
 */
/** `w.media({ max_chars, source })`. */
declare const media: DefinedWidget<[], {
    max_chars: Check$4<number>;
    source: Check$4<{
        player: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["max_chars", "source"]>;

/**
 * @typedef {import('../../lunebar/services/svc.js').NetworkService} NetworkService
 * @typedef {import('../../lunebar/services/svc.js').NetworkLink} NetworkLink
 */
/** `w.network({ label, max_chars, format, editor, source })`. */
declare const network: DefinedWidget<[], {
    label: Check$4<boolean>;
    max_chars: Check$4<number>;
    format: Check$4<(...args: any[]) => unknown>;
    editor: typeof command_or_null;
    source: Check$4<{
        links: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["label", "max_chars", "format", "editor", "source"]>;

/**
 * @typedef {import('../../lunebar/services/svc.js').NotificationsService} NotificationsService
 * @typedef {{ dropdown: { open: () => void } | null }} Self
 */
/** `w.notifications({ badge, source })`. */
declare const notifications: DefinedWidget<[], {
    badge: Check$4<boolean>;
    source: Check$4<{
        count: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["badge", "source"]>;

/**
 * @typedef {import('../lunebar/services/svc.js').BatteryService} BatteryService
 * @typedef {import('../lunebar/services/svc.js').Battery} Battery
 */
/** `w.peripherals({ warning, critical, source })`. */
declare const peripherals: DefinedWidget<[], {
    warning: Check$4<number>;
    critical: Check$4<number>;
    source: Check$4<{
        devices: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["warning", "critical", "source"]>;

/** @param {unknown} v */
declare function commands_check(v: unknown): string | null;
/** `w.power_menu({ commands, source })`. */
declare const power_menu: DefinedWidget<[], {
    commands: typeof commands_check;
    source: Check$4<{
        can: Signal$3<any>;
    } & Record<string, unknown>>;
}, string[]>;

/** `w.power_profile({ label, names, source })`. */
declare const power_profile: DefinedWidget<[], {
    label: Check$4<boolean>;
    names: Check$2<Record<string, string>>;
    source: Check$4<{
        profile: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["label", "names", "source"]>;

/** @param {unknown} v */
declare const source_option: (v: unknown) => "an object of services" | null;
/** `w.quick_settings({ source })`. */
declare const quick_settings: DefinedWidget<[], {
    source: typeof source_option;
}, readonly ["source"]>;

/** `w.stay_awake({ source })`. */
declare const stay_awake: DefinedWidget<[], {
    source: Check$4<{
        stay_awake: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["source"]>;

/**
 * `w.system({ show, levels, format, graph, history, warning, source, sensors })`.
 */
declare const system: DefinedWidget<[], {
    show: Check$2<("cpu" | "memory" | "temperature")[]>;
    levels: Check$4<unknown>;
    format: Check$4<unknown>;
    graph: Check$4<boolean>;
    history: Check$4<unknown>;
    warning: Check$2<string | null | undefined>;
    source: Check$4<{
        cpu: Signal$3<any>;
    } & Record<string, unknown>>;
    sensors: Check$4<{
        temperature: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["show", "levels", "format", "graph", "history", "source", "sensors"]>;

/** `w.tray({ hidden, passive, source })`. */
declare const tray: DefinedWidget<[], {
    hidden: Check$2<any[]>;
    passive: Check$4<boolean>;
    source: Check$4<{
        items: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["hidden", "passive", "source"]>;

/**
 * @typedef {import('../lunebar/services/svc.js').AudioService} AudioService
 * @typedef {import('../lunebar/services/svc.js').Writable} Writable
 *
 * @typedef {object} Part one of the widget's two halves
 * @property {'output' | 'mic'} kind its class
 * @property {() => import('../lunebar/icons/icon.js').IconRef | string | null} shown its icon
 * @property {Writable} level
 * @property {Writable} muted
 * @property {() => boolean} [visible]
 */
/** @param {unknown} v */
declare const mic_option: (v: unknown) => "'recording', true or false" | null;
/** `w.volume({ scroll_step, mic, percent, streams, inputs, source })`. */
declare const volume: DefinedWidget<[], {
    scroll_step: Check$4<number>;
    mic: typeof mic_option;
    percent: Check$4<boolean>;
    streams: Check$4<boolean>;
    inputs: Check$4<boolean>;
    source: Check$4<{
        volume: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["scroll_step", "mic", "percent", "streams", "inputs", "source"]>;

type Units = 'metric' | 'imperial';
type Api = {
    forecast: string;
    geocoding: string;
    reverse: string;
};

/** @typedef {import('./data.js').Forecast} Forecast */
/** @typedef {import('./data.js').Weather} Weather */
/**
 * `w.weather({ location, units, refresh, api })`. Its forecast is made once per call, so every
 * bar shares one.
 */
declare const weather: DefinedWidget<[], {
    location: Check$4<string | {
        latitude: number;
        longitude: number;
        name?: string;
    } | null | undefined>;
    units: Check$4<Units | null | undefined>;
    refresh: Check$4<string | number | null | undefined>;
    api: Check$4<Partial<Api> | null | undefined>;
}, string[]>;

/** @typedef {import('../../lunebar/services/svc.js').Window} Window */
/** `w.focused_window({ max_chars, icon, format, output, source })`. */
declare const focused_window: DefinedWidget<[], {
    max_chars: Check$4<number>;
    icon: Check$4<boolean>;
    format: Check$4<(...args: any[]) => unknown>;
    output: Check$4<"any" | "own">;
    source: Check$4<{
        windows: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["max_chars", "icon", "format", "output", "source"]>;

/**
 * @typedef {import('../../lunebar/services/svc.js').Window} Window
 * @typedef {import('../../lunebar/services/svc.js').Workspace} Workspace
 * @typedef {{ id: string, app_id: string, windows: Window[] }} App an icon's windows
 * @typedef {'all' | 'output' | 'workspace'} Filter
 */
/** `w.taskbar({ group, filter, source })`. */
declare const taskbar: DefinedWidget<[], {
    group: Check$4<boolean>;
    filter: Check$4<"all" | "output" | "workspace">;
    source: Check$4<{
        windows: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["group", "filter", "source"]>;

/** @typedef {import('../../lunebar/services/svc.js').Window} Window */
/** `w.urgent({ source })`. */
declare const urgent: DefinedWidget<[], {
    source: Check$4<{
        windows: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["source"]>;

/**
 * @typedef {import('../../lunebar/services/svc.js').Workspace} Workspace
 * @typedef {import('../../lunebar/services/svc.js').Window} Window
 * @typedef {import('../../lunebar/reactive/signal.js').Signal<Map<string, Window[]> | null>} ByWorkspace
 */
/** `w.workspaces({ output, format, apps, scroll, source })`. */
declare const workspaces: DefinedWidget<[], {
    output: Check$4<"all" | "own">;
    format: Check$4<(...args: any[]) => unknown>;
    apps: Check$4<boolean>;
    scroll: Check$4<boolean>;
    source: Check$4<{
        workspaces: Signal$3<any>;
    } & Record<string, unknown>>;
}, readonly ["output", "format", "apps", "scroll", "source"]>;

declare const ______builtins_all_js_battery: typeof battery;
declare const ______builtins_all_js_bluetooth: typeof bluetooth;
declare const ______builtins_all_js_brightness: typeof brightness;
declare const ______builtins_all_js_clock: typeof clock;
declare const ______builtins_all_js_focused_window: typeof focused_window;
declare const ______builtins_all_js_media: typeof media;
declare const ______builtins_all_js_network: typeof network;
declare const ______builtins_all_js_notifications: typeof notifications;
declare const ______builtins_all_js_peripherals: typeof peripherals;
declare const ______builtins_all_js_power_menu: typeof power_menu;
declare const ______builtins_all_js_power_profile: typeof power_profile;
declare const ______builtins_all_js_quick_settings: typeof quick_settings;
declare const ______builtins_all_js_stay_awake: typeof stay_awake;
declare const ______builtins_all_js_system: typeof system;
declare const ______builtins_all_js_taskbar: typeof taskbar;
declare const ______builtins_all_js_tray: typeof tray;
declare const ______builtins_all_js_urgent: typeof urgent;
declare const ______builtins_all_js_volume: typeof volume;
declare const ______builtins_all_js_weather: typeof weather;
declare const ______builtins_all_js_workspaces: typeof workspaces;
declare namespace ______builtins_all_js {
  export {
    ______builtins_all_js_battery as battery,
    ______builtins_all_js_bluetooth as bluetooth,
    ______builtins_all_js_brightness as brightness,
    ______builtins_all_js_clock as clock,
    ______builtins_all_js_focused_window as focused_window,
    ______builtins_all_js_media as media,
    ______builtins_all_js_network as network,
    ______builtins_all_js_notifications as notifications,
    ______builtins_all_js_peripherals as peripherals,
    ______builtins_all_js_power_menu as power_menu,
    ______builtins_all_js_power_profile as power_profile,
    ______builtins_all_js_quick_settings as quick_settings,
    ______builtins_all_js_stay_awake as stay_awake,
    ______builtins_all_js_system as system,
    ______builtins_all_js_taskbar as taskbar,
    ______builtins_all_js_tray as tray,
    ______builtins_all_js_urgent as urgent,
    ______builtins_all_js_volume as volume,
    ______builtins_all_js_weather as weather,
    ______builtins_all_js_workspaces as workspaces,
  };
}

type EmptyText = Signal$3<string | number | null> | (() => string | number | null) | string | number | null;
type Empty = {
    icon?: IconRef | string | null | Signal$3<IconRef | string | null> | (() => IconRef | string | null);
    title?: EmptyText;
    note?: EmptyText;
    action?: Child$1;
};

type Confirm = true | string | {
    prompt?: string;
    timeout?: number | string;
};

declare const primitives: {
    row: WidgetFunction<readonly ["children"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        gap: Prop<"lg" | "md" | "none" | "sm" | "xs" | null, true>;
        homogeneous: Prop<boolean, true>;
    }>;
    column: WidgetFunction<readonly ["children"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        gap: Prop<"lg" | "md" | "none" | "sm" | "xs" | null, true>;
        homogeneous: Prop<boolean, true>;
    }>;
    group: WidgetFunction<readonly ["children"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        gap: Prop<"lg" | "md" | "none" | "sm" | "xs" | null, true>;
    }>;
    grid: WidgetFunction<readonly ["children"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        columns: Prop<number, true>;
        gap: Prop<"lg" | "md" | "none" | "sm" | "xs" | null, true>;
        homogeneous: Prop<boolean, true>;
    }>;
    flow: WidgetFunction<readonly ["children"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        max_per_line: Prop<number, true>;
        spacing: Prop<number, true>;
        homogeneous: Prop<boolean, true>;
    }>;
    scroll: WidgetFunction<readonly ["children"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        max_height: Prop<number, true>;
        max_width: Prop<number, true>;
        horizontal: Prop<boolean, true>;
    }>;
    overlay: WidgetFunction<readonly ["children"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
    }>;
    stack: WidgetFunction<readonly ["page", "pages"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        page: Prop<unknown, true>;
        pages: Prop<unknown, false>;
        transition: Prop<string, true>;
    }>;
    revealer: WidgetFunction<readonly ["reveal", "children"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        reveal: Prop<boolean, true>;
        transition: Prop<string, true>;
        duration: Prop<string | number, true>;
    }>;
    separator: WidgetFunction<readonly [], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        orientation: Prop<"horizontal" | "vertical", true>;
    }>;
    label: WidgetFunction<readonly ["text"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        text: Prop<string | number | null, true>;
        markup: Prop<boolean, false>;
        max_chars: Prop<number, true>;
        min_chars: Prop<number, true>;
        wrap: Prop<boolean, true>;
        xalign: Prop<number, true>;
    }>;
    text: WidgetFunction<readonly ["text"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        text: Prop<string | number | null, true>;
        markup: Prop<boolean, false>;
        max_chars: Prop<number, true>;
        min_chars: Prop<number, true>;
        wrap: Prop<boolean, true>;
        xalign: Prop<number, true>;
        role: Prop<"body" | "caption" | "detail" | "display" | "note" | "title", false>;
    }>;
    title: WidgetFunction<readonly ["text"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        text: Prop<string | number | null, true>;
        markup: Prop<boolean, false>;
        max_chars: Prop<number, true>;
        min_chars: Prop<number, true>;
        wrap: Prop<boolean, true>;
        xalign: Prop<number, true>;
    }>;
    caption: WidgetFunction<readonly ["text"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        text: Prop<string | number | null, true>;
        markup: Prop<boolean, false>;
        max_chars: Prop<number, true>;
        min_chars: Prop<number, true>;
        wrap: Prop<boolean, true>;
        xalign: Prop<number, true>;
    }>;
    detail: WidgetFunction<readonly ["text"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        text: Prop<string | number | null, true>;
        markup: Prop<boolean, false>;
        max_chars: Prop<number, true>;
        min_chars: Prop<number, true>;
        wrap: Prop<boolean, true>;
        xalign: Prop<number, true>;
    }>;
    note: WidgetFunction<readonly ["text"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        text: Prop<string | number | null, true>;
        markup: Prop<boolean, false>;
        max_chars: Prop<number, true>;
        min_chars: Prop<number, true>;
        wrap: Prop<boolean, true>;
        xalign: Prop<number, true>;
    }>;
    display: WidgetFunction<readonly ["text"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        text: Prop<string | number | null, true>;
        markup: Prop<boolean, false>;
        max_chars: Prop<number, true>;
        min_chars: Prop<number, true>;
        wrap: Prop<boolean, true>;
        xalign: Prop<number, true>;
    }>;
    icon: WidgetFunction<readonly ["icon"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        icon: Prop<string | IconRef | null, true>;
    }>;
    image: WidgetFunction<readonly ["src"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        src: Prop<unknown, true>;
        fit: Prop<string, true>;
    }>;
    progress: WidgetFunction<readonly ["value"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        value: Prop<number, true>;
        min: Prop<number, true>;
        max: Prop<number, true>;
        marks: Prop<unknown, true>;
        orientation: Prop<"horizontal" | "vertical", true>;
    }>;
    spinner: WidgetFunction<readonly ["spinning"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        spinning: Prop<boolean, true>;
    }>;
    graph: WidgetFunction<readonly ["values"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        values: Prop<(number | null | undefined)[], true>;
        kind: Prop<"area" | "bars" | "line", true>;
        min: Prop<number | null, true>;
        max: Prop<number | null, true>;
        reference: Prop<number | null, true>;
        smooth: Prop<boolean, true>;
    }>;
    button: WidgetFunction<readonly ["children"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        confirm: Prop<Confirm, false>;
    }>;
    icon_button: WidgetFunction<readonly ["icon"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        confirm: Prop<Confirm, false>;
        icon: Prop<string | IconRef | null, true>;
    }>;
    slider: WidgetFunction<readonly ["value"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        value: Prop<number | null, true>;
        min: Prop<number, true>;
        max: Prop<number, true>;
        step: Prop<number, true>;
        orientation: Prop<"horizontal" | "vertical", true>;
        live: Prop<boolean, false>;
        on_change: Prop<(...args: any[]) => unknown, false>;
    }>;
    switch: WidgetFunction<readonly ["active"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        active: Prop<boolean, true>;
        on_toggle: Prop<(...args: any[]) => unknown, false>;
    }>;
    entry: WidgetFunction<readonly ["text"], {
        name: Prop<string, false>;
        class: Prop<string | (Signal$3<any> | (() => unknown) | ClassNames)[] | Record<string, unknown> | null, true>;
        id: Prop<string, false>;
        tone: Prop<string | null, true>;
        emphasis: Prop<string | null, true>;
        variant: Prop<string | null, true>;
        size: Prop<string | null, true>;
        surface: Prop<string | null, true>;
        visible: Prop<boolean, true>;
        tooltip: Prop<string | number | object | null, true>;
        tooltip_markup: Prop<string | number | null, true>;
        sensitive: Prop<boolean, true>;
        hexpand: Prop<boolean, true>;
        vexpand: Prop<boolean, true>;
        halign: Prop<"center" | "end" | "fill" | "start", true>;
        valign: Prop<"center" | "end" | "fill" | "start", true>;
        span: Prop<number, true>;
        min_width: Prop<number, true>;
        min_height: Prop<number, true>;
        on_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_right_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_middle_click: Prop<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown), false>;
        on_scroll: Prop<(...args: any[]) => unknown, false>;
        on_hover: Prop<(...args: any[]) => unknown, false>;
        dropdown: Prop<false | Blueprint | Content | DropdownSpec, false>;
        status: Prop<StatusProtocol, false>;
        text: Prop<string | number | null, true>;
        placeholder: Prop<string, true>;
        password: Prop<boolean, false>;
        on_change: Prop<(...args: any[]) => unknown, false>;
        on_submit: Prop<(...args: any[]) => unknown, false>;
    }>;
    each: WidgetFunction<readonly ["items", "row"], {
        items: Prop<unknown, true>;
        key: Prop<unknown, false>;
        row: Prop<(...args: any[]) => unknown, false>;
    }>;
    show: WidgetFunction<readonly ["when", "child", "fallback"], {
        when: Prop<unknown, true>;
        child: Prop<unknown, false>;
        fallback: Prop<unknown, false>;
    }>;
    match: WidgetFunction<readonly ["value", "cases", "fallback"], {
        value: Prop<unknown, true>;
        cases: Prop<unknown, false>;
        fallback: Prop<unknown, false>;
    }>;
    dropdown: typeof dropdown;
    counter: DefinedWidget<readonly [Check$3<string | IconRef | null>, Check$4<unknown>], {
        hide_zero: Check$4<boolean>;
    }, readonly ["hide_zero"]>;
    meter: DefinedWidget<readonly [Check$3<string | IconRef | null>, Check$4<unknown>], {
        label: Check$4<string | number | null>;
        levels: Check$3<unknown>;
        below: Check$4<boolean>;
        max: Check$4<number>;
        step: Check$4<number>;
        format: Check$3<unknown>;
        graph: Check$3<unknown>;
        progress: Check$4<boolean>;
        value_chars: Check$4<number>;
        tone: Check$4<string | null>;
    }, readonly ["label", "levels", "below", "step", "format", "graph", "progress", "value_chars"]>;
    toggle: DefinedWidget<readonly [Check$4<unknown>], {
        icons: Check$3<unknown>;
        label: Check$4<string | number | null>;
        note: Check$4<string | number | null>;
        on_toggle: Check$4<(...args: any[]) => unknown>;
    }, readonly ["icons", "label", "on_toggle"]>;
    cycle: DefinedWidget<readonly [Check$4<unknown>, Check$4<unknown>], {
        names: Check$3<unknown>;
        icons: Check$3<unknown>;
        tones: Check$3<unknown>;
        label: Check$4<boolean>;
        label_chars: Check$4<number>;
        on_change: Check$4<(...args: any[]) => unknown>;
    }, readonly ["names", "icons", "tones", "label", "label_chars", "on_change"]>;
    actions: DefinedWidget<readonly [Check$3<unknown>], {}, []>;
    menu: DefinedWidget<readonly [Check$3<string | IconRef | null>, Check$3<unknown>], {}, []>;
    banner: DefinedWidget<readonly [Check$4<string | number | null>], {}, []>;
    chip: DefinedWidget<readonly [Check$4<string | number | null>], {
        icon: Check$3<string | IconRef | null>;
        on_click: Check$4<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown)>;
    }, readonly ["on_click"]>;
    empty: DefinedWidget<readonly [Check$3<string | IconRef | null>, Check$4<string | number | null>], {
        note: Check$4<string | number | null>;
        loading: Check$4<boolean>;
        action: Check$4<unknown>;
    }, readonly ["action"]>;
    gauge: DefinedWidget<readonly [Check$4<number | null | undefined>], {
        caption: Check$4<string | number | null>;
        low: Check$4<string | number | null>;
        high: Check$4<string | number | null>;
        min: Check$4<number>;
        max: Check$4<number>;
        marks: Check$3<unknown>;
        format: Check$3<unknown>;
    }, readonly ["format"]>;
    ranked: DefinedWidget<readonly [Check$4<string | number | null>, Check$4<number | null | undefined>], {
        max: Check$4<number>;
        format: Check$3<unknown>;
    }, readonly ["format"]>;
    facts: DefinedWidget<readonly [Check$3<unknown>], {
        key: Check$3<unknown>;
        gap: Check$4<"lg" | "md" | "none" | "sm" | "xs">;
        wrap: Check$4<boolean>;
        max_chars: Check$4<number>;
    }, readonly ["key", "gap", "wrap", "max_chars"]>;
    table: DefinedWidget<readonly [Check$3<unknown>], {
        columns: Check$4<number>;
        keys: Check$4<boolean>;
        key: Check$3<unknown>;
        gap: Check$4<"lg" | "md" | "none" | "sm" | "xs">;
    }, readonly ["keys", "key", "gap"]>;
    message: DefinedWidget<[], {
        icon: Check$3<string | IconRef | null>;
        title: Check$4<string | number | null>;
        body: Check$4<string | number | null>;
        time: Check$4<string | number | null>;
        source: Check$4<string | number | null>;
        actions: Check$3<unknown>;
        key: Check$3<unknown>;
        dismiss: Check$4<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown)>;
        dismissable: Check$4<boolean>;
        on_click: Check$4<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown)>;
        sensitive: Check$4<boolean>;
    }, readonly ["key", "dismiss", "on_click"]>;
    header: DefinedWidget<readonly [Check$4<string | number | null>], {
        subtitle: Check$4<string | number | null>;
        icon: Check$3<string | IconRef | null>;
        pill: Check$4<unknown>;
        trailing: Check$4<unknown>;
    }, readonly ["trailing"]>;
    panel: DefinedWidget<[], {
        title: Check$4<string | number | null>;
        subtitle: Check$4<string | number | null>;
        icon: Check$3<string | IconRef | null>;
        actions: Check$4<unknown[]>;
        status: Check$4<StatusProtocol>;
        width: Check$4<"lg" | "md" | "sm">;
        body: Check$4<unknown>;
        empty: Check$4<Empty>;
        footer: Check$4<unknown>;
    }, readonly ["actions", "status", "width", "body", "empty", "footer"]>;
    section: DefinedWidget<readonly [Check$4<string | number | null>, Check$4<unknown>], {
        flat: Check$4<boolean>;
    }, readonly [1, "flat"]>;
    stat: DefinedWidget<readonly [Check$4<string | number | null>, Check$4<string | number | null>], {
        detail: Check$4<string | number | null>;
        note: Check$4<string | number | null>;
        progress: Check$4<number>;
        max: Check$4<number>;
        marks: Check$3<unknown>;
        chart: Check$4<(number | null | undefined)[]>;
        chart_kind: Check$4<"area" | "bars" | "line">;
        compact: Check$4<boolean>;
    }, readonly ["compact"]>;
    item: DefinedWidget<[], {
        icon: Check$3<string | IconRef | null>;
        mark: Check$4<unknown>;
        checked: Check$4<boolean>;
        lead: Check$4<unknown>;
        title: Check$4<string | number | null>;
        subtitle: Check$4<string | number | null>;
        max_chars: Check$4<number>;
        trailing: Check$4<unknown>;
        selected: Check$4<boolean>;
        busy: Check$4<boolean>;
        error: Check$4<unknown>;
        expanded: Check$4<boolean>;
        body: Check$4<unknown>;
        on_click: Check$4<(string | Signal$3<any> | (() => unknown))[] | ((...args: any[]) => unknown)>;
        confirm: Check$3<Confirm>;
        sensitive: Check$4<boolean>;
        tone: Check$4<string | null>;
    }, readonly ["mark", "lead", "trailing", "body", "on_click", "confirm"]>;
    level: DefinedWidget<readonly [Check$4<unknown>], {
        icon: Check$3<string | IconRef | null>;
        name: Check$4<string | number | null>;
        subtitle: Check$4<string | number | null>;
        muted: Check$4<boolean>;
        max: Check$4<number>;
        step: Check$4<number>;
    }, readonly [0]>;
    choices: DefinedWidget<readonly [Check$4<unknown>, Check$4<string[]>], {
        names: Check$4<unknown>;
        icons: Check$4<unknown>;
    }, readonly [0, "names", "icons"]>;
    list: DefinedWidget<readonly [Check$3<unknown>, Check$4<(...args: any[]) => unknown>], {
        key: Check$3<unknown>;
        empty: Check$4<string | number | null>;
        empty_icon: Check$3<string | IconRef | null>;
        status: Check$4<StatusProtocol>;
        gap: Check$4<"lg" | "md" | "none" | "sm" | "xs">;
    }, readonly [1, "key", "status", "gap"]>;
    strip: DefinedWidget<readonly [Check$3<unknown>, Check$4<(...args: any[]) => unknown>], {
        key: Check$3<unknown>;
    }, readonly [1, "key"]>;
    module: DefinedWidget<readonly [Check$4<unknown>], {}, readonly [0]>;
    /**
     * `w.define(type, spec)`: the `check` across content and options is Lunebar's own.
     *
     * @template {readonly import('../validate/checks.js').Check<any>[]} [const C=[]]
     * @template {Record<string, import('../validate/checks.js').Check<any>>} [O=Record<string, any>]
     * @template {readonly (string | number)[]} [const F=[]]
     * @param {string} type
     * @param {import('./runtime/define.js').Spec<C, O, F>} spec
     * @returns {import('./runtime/define.js').DefinedWidget<C, O, F>}
     */
    define: <const C extends readonly Check$4<any>[] = [], O extends Record<string, Check$4<any>> = Record<string, any>, const F extends readonly (string | number)[] = []>(type: string, spec: Spec<C, O, F>) => DefinedWidget<C, O, F>;
};
type Builtins = typeof ______builtins_all_js;
/** @typedef {typeof import('../../builtins/all.js')} Builtins */
/** The widget primitives and built-ins: `w.row`, `w.label`, `w.clock`, ... (widgets.md). */
declare const w: Readonly<typeof primitives & Builtins>;

/** @typedef {import('../../reactive/signal.js').Signal} Signal */
/**
 * A record whose every field is a cached signal of that field of `item`'s current value, or for
 * a method, a function calling it on the current value.
 *
 * @param {unknown} item a signal, a function (made into a derive) or a value
 * @returns {Record<string, any>} each field a `Field`, or a function for a method: which one
 *   depends on the item, so callers use it as they would the item's own field
 */
declare function fields(item: unknown): Record<string, any>;

type Config = Config$1;
type BarConfig = BarConfig$1;
type ConfigOverride = ConfigOverride$1;
type Check<T = unknown> = Check$4<T>;
/**
 * @typedef {import('./runtime/config.js').Config} Config The default export of `init.js`: its
 *   bars, theme and the other top-level keys.
 */
/**
 * @typedef {import('./runtime/config.js').BarConfig} BarConfig One bar's options: where it goes,
 *   its size and its sections.
 */
/**
 * @typedef {import('./runtime/config.js').ConfigOverride} ConfigOverride A per-host file's default
 *   export, merged over the config; a key set to `null` removes it.
 */
/**
 * @template [T=unknown]
 * @typedef {import('./validate/checks.js').Check<T>} Check A `w.define` check,
 *   `(value) => null | 'what was expected'`; `T`, what passes, types the option it checks.
 */
/** Lunebar's version, such as `'0.1.0'`. */
declare const version: string;
/** The machine's host name, for per-host files: `` try_import(`hosts/${hostname}.js`) ``. */
declare const hostname: string;
/**
 * The environment the bar was started with, read once: `` env.XDG_RUNTIME_DIR ``; a variable that
 * isn't set is `undefined`.
 *
 * @type {Readonly<Record<string, string | undefined>>}
 */
declare const env: Readonly<Record<string, string | undefined>>;
/** The config folder: `--config`, else `$XDG_CONFIG_HOME/lunebar`. */
declare const config_dir: string;
/**
 * Imports `path`, resolved against the config folder (not the calling file), or returns `null`
 * when the file doesn't exist. Any other failure, such as a syntax error in the file, rejects. The
 * path is watched even while the file is missing, so creating it later reloads the config.
 *
 * @param {string} path relative to the config folder, or absolute
 * @returns {Promise<Record<string, any> | null>} the module's namespace object
 */
declare function try_import(path: string): Promise<Record<string, any> | null>;
/**
 * A writable signal; without `init`, pending until its first set.
 *
 * @template T
 * @param {T} [init]
 * @returns {State<T>}
 */
declare function state<T>(init?: T): State$2<T>;
declare function derive<T>(fn: () => Generator<unknown, T, any>, opts?: {
    init?: T;
    linger?: number | string;
}): AsyncDerive<T>;
declare function derive<T>(fn: () => T): Derive$1<T>;

/**
 * `bar.dropdowns.<name>(options)`: the built-in dropdowns' content, to open from your own widget:
 * `w.icon(bar.icon.wifi(60), { dropdown: bar.dropdowns.network() })`.
 */
declare const dropdowns: Readonly<{
    bluetooth: (options?: Record<string, unknown> | undefined) => Blueprint;
    bluetooth_devices: (options?: Record<string, unknown> | undefined) => Blueprint;
    bluetooth_nearby: (options?: Record<string, unknown> | undefined) => Blueprint;
    brightness: (options?: Record<string, unknown> | undefined) => Blueprint;
    calendar: (options?: Record<string, unknown> | undefined) => Blueprint;
    media: (options?: Record<string, unknown> | undefined) => Blueprint;
    mixer: (options?: Record<string, unknown> | undefined) => Blueprint;
    network: (options?: Record<string, unknown> | undefined) => Blueprint;
    network_connection: (options?: Record<string, unknown> | undefined) => Blueprint;
    notifications: (options?: Record<string, unknown> | undefined) => Blueprint;
    vpn_profiles: (options?: Record<string, unknown> | undefined) => Blueprint;
    wifi_networks: (options?: Record<string, unknown> | undefined) => Blueprint;
    peripherals: (options?: Record<string, unknown> | undefined) => Blueprint;
    power_menu: (options?: Record<string, unknown> | undefined) => Blueprint;
    power_profiles: (options?: Record<string, unknown> | undefined) => Blueprint;
    quick_settings: (options?: Record<string, unknown> | undefined) => Blueprint;
    sensors: (options?: Record<string, unknown> | undefined) => Blueprint;
    system: (options?: Record<string, unknown> | undefined) => Blueprint;
    weather: (options?: Record<string, unknown> | undefined) => Blueprint;
}>;

export { AbortError, ExecError, HttpError, PickError, action, after, all, apps, arming, caps, check, config_dir, dbus, derive, dropdown$1 as dropdown, dropdowns, effect, env, every, exec, family, fields, follow, format_d as format, history, hostname, http_d as http, icon, ipc_d as ipc, levels, on_cleanup, poll, process, race, read, secret, service, sleep, socket, source, spawn, state, svc, tone, try_import, version, w, watch_d as watch, ws };
export type { BarConfig, Check, Config, ConfigOverride, Derive, Signal$1 as Signal, Source, State, Subscription, WebSocket };
