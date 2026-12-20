// The host functions Rust installs as `__host` (architecture.md, "The bridge"), declared once so
// tsc checks every call. Four kinds, as calls.rs registers them:
// - `Functions` answer at once;
// - `Requests` are called through host.js's `request` as `name(...args, token, callback)` and
//   answer once with `result`;
// - `Openings` are called through `open` the same way and answer with the handle of what they
//   opened, then report on it;
// - `Subscriptions` are called through `subscribe` as `name(...args, callback)` and return a handle
//   at once, then report on it.
// Values are plain; handles, tokens and callbacks are numbers. A Rust test
// (`app::host::tests::declares_every_host_function`) checks these names against the registered
// ones; keep one member per line at four spaces, as it reads them.

/** A handle the host holds for JS: a widget, a stream, a timer, a token. 0 is none. */
export type HandleId = number;
/** An owner's cancel token (`token()`); freeing it cancels the calls that took it. */
export type Token = number;
/** A callback host.js registered, for the host to report to. */
export type CallbackId = number;

declare const json: unique symbol;

/**
 * JSON text of a `T`, as D-Bus values and picked output cross (parsing in QuickJS is cheaper than
 * building large trees through the engine). Not a string to tsc: read it with host.js's
 * `parse_json`.
 */
export interface JsonText<T = unknown> {
    readonly [json]: T;
}

/** What the bar runs in. */
export interface Info {
    version: string;
    config_dir: string;
    home_dir: string;
    hostname: string;
    env: Record<string, string>;
    test_file: string | null;
    display: boolean;
}

/** Where a widget sits on its output; `x` from the window's left edge. */
export interface Geometry {
    x: number;
    width: number;
    window_width: number;
    window_height: number;
    monitor_height: number | null;
}

/** A widget and everything under it, for tests (`inspect`). */
export interface Inspected {
    /** Its handle, when JS made it: what `emit` takes. */
    id: HandleId | null;
    type: string;
    classes: string[];
    visible: boolean;
    sensitive: boolean;
    /** A label's text. */
    text: string | null;
    /** A label cuts its text with "…" past its width. */
    ellipsized: boolean;
    /** Its tooltip text. */
    tooltip: string | null;
    /** A label's horizontal alignment, 0 (start) to 1 (end). */
    xalign: number | null;
    /** A grid child's cell. */
    cell: { column: number; row: number; width: number } | null;
    hexpand: boolean;
    checked: boolean;
    children: Inspected[];
}

/** A built-in service's shape and current values (service.js). */
export interface ServiceState {
    table: import('./service.js').Table;
    /** Neutral values until `ready`. */
    values: Record<string, unknown>;
    /** Whether the service published a snapshot; until then its fields are pending. */
    ready: boolean;
}

/** An app's desktop entry. */
export interface AppEntry {
    id: string;
    name: string;
    icon: string | null;
    actions: { id: string; name: string }[];
}

/** What `http` sends. */
export interface HttpRequest {
    method: string;
    url: string;
    headers: Record<string, string>;
    body: string | undefined;
    /** Seconds. */
    timeout: number;
    /** A jq program for a 2xx body. */
    pick: string | undefined;
}

/** What `http` answers, for any status. */
export interface HttpAnswer {
    status: number;
    reason: string;
    /** Lower-case names; repeats joined by `, `. */
    headers: Record<string, string>;
    text: string;
    /** The picked body, replacing `text`; null when not picked. */
    picked: JsonText | null;
}

/** Where `bar.dbus`'s test service is (`dbus_service`). */
export interface DBusService {
    name: string;
    path: string;
    manager: string;
}

/** A local HTTP server's request, as the test server saw it. */
export interface HttpHit {
    method: string;
    path: string;
    query: string;
    headers: Record<string, string>;
    body: string;
}

/** The host functions that answer at once. */
export interface Functions {
    // The engine's own (quickjs/host_object.rs).
    set_dispatch(dispatch: (id: CallbackId, kind: string, payload: unknown) => void): void;
    gc(): void;
    // The runtime (core.rs).
    info(): Info;
    exit(code: number): void;
    free(handle: HandleId): void;
    handle_counts(): Record<string, number>;
    track_module(path: string): void;
    log(
        level: string,
        source: string,
        widget: string | null,
        file: string | null,
        line: number,
        message: string,
    ): void;
    print(text: string, stderr?: boolean): void;
    file_exists(path: string): boolean;
    monotonic_us(): number;
    real_us(): number;
    // Time (time.rs).
    format_time(format: string, unix_us: number, timezone: string | null): string;
    // I/O (io.rs).
    token(): Token;
    spawn_detached(argv: string[]): void;
    write(stream: HandleId, text: string): void;
    // Services (services.rs).
    service_state(name: string): ServiceState;
    service_call(name: string, method: string, args: unknown[]): unknown;
    service_acquire(name: string, feed: string): HandleId;
    service_touch(name: string, feed: string): void;
    service_write(
        name: string,
        list: string | null,
        id: unknown,
        field: string,
        value: unknown,
    ): void;
    service_configure(name: string, options: unknown): void;
    service_configure_all(services: Record<string, unknown>): void;
    caps(): Record<string, boolean>;
    // Widgets (widgets.rs, geometry.rs, icons.rs).
    widget(type: string): HandleId;
    set(widget: HandleId, property: string, value: unknown): void;
    get(widget: HandleId, property: string): unknown;
    classes(widget: HandleId, add: string[], remove: string[]): void;
    place(parent: HandleId, child: HandleId, after: HandleId): void;
    remove(parent: HandleId, child: HandleId): void;
    invoke(widget: HandleId, method: string, ...args: unknown[]): unknown;
    emit(widget: HandleId, event: string, value: unknown): void;
    inspect(widget: HandleId): Inspected;
    geometry(widget: HandleId): Geometry | null;
    show_icon(image: HandleId, kind: string, value: string | number | null): void;
    glyph_covered(codepoint: number): boolean;
    app_launch(id: string, action: string | null): void;
    // IPC (ipc.rs).
    ipc_reply(request: number, ok: boolean, value: unknown): void;
    // The app's (app/host.rs): absent from `lunebar --test` and `lunebar check`.
    set_bars(placements: unknown[]): void;
    set_content(key: string, widget: HandleId): void;
    set_styles(options: { theme: string; base_style: boolean }): void;
    config_loaded(name: string, options: { notify_errors: boolean; error: string | null }): void;
    config_failed(message: string): void;
    is_reload(): boolean;
    // Tests' only (testing.rs).
    temp_dir(): string;
    write_file(path: string, text: string): void;
    remove_file(path: string): void;
    read_text(path: string): string | null;
    ipc_names(): string[];
    fake_compositor(state: unknown): void;
    compositor_commands(): string[];
    test_window(widget: HandleId, width?: number, height?: number): HandleId;
    /** The shipped stylesheets and the folder's `style.css` on the display, as a bar has them; the parse errors. */
    load_styles(config_dir: string): string[];
    /** The least width GTK gives a widget, which CSS `min-width` raises. */
    minimum_width(widget: HandleId): number;
    keyboard_mode(widget: HandleId): 'none' | 'on_demand' | 'exclusive' | null;
    fake_apps(apps: unknown[]): void;
    icon_shown(image: HandleId): { kind: string; value: string | null } | null;
    picture_shown(picture: HandleId): number | null;
    icon_theme_has(name: string): boolean;
    server_send(server: HandleId, text: string): void;
    server_drop(server: HandleId): void;
    fake_audio(snapshot: unknown): void;
    audio_requests(): string[];
    audio_following(): { devices: boolean; streams: boolean };
    fake_battery(snapshot: unknown): void;
    battery_following(): boolean;
    fake_location(snapshot: unknown): void;
    location_following(): boolean;
    fake_brightness(snapshot: unknown): void;
    /** The snapshot the next follow sets, as the backlights are read as the feed starts. */
    fake_brightness_on_follow(snapshot: unknown): void;
    brightness_requests(): [string, number][];
    brightness_following(): { levels: boolean; live: boolean };
    fake_sensors(snapshot: unknown): void;
    sensors_following(): boolean;
    fake_system(snapshot: unknown): void;
    system_following(): { totals: boolean; details: boolean; processes: boolean };
    fake_media(snapshot: unknown): void;
    media_requests(): string[];
    media_following(): { players: boolean; position: boolean };
    fake_power(snapshot: unknown): void;
    power_requests(): string[];
    fake_network(snapshot: unknown): void;
    network_requests(): string[];
    network_following(): { state: boolean; networks: boolean; rates: boolean };
    fake_bluetooth(snapshot: unknown): void;
    bluetooth_requests(): string[];
    bluetooth_following(): { devices: boolean; discovery: boolean };
    fake_tray(snapshot: unknown): void;
    tray_requests(): string[];
    tray_following(): boolean;
    http_server(): string;
    http_route(path: string, route: { status?: number; headers?: object; body?: string }): void;
    http_hits(): HttpHit[];
    ws_push(text: string): void;
    ws_close(code: number): void;
    dbus_own(owned: boolean): void;
    dbus_count(count: number): void;
    dbus_server(name: string): void;
    /** On `dbus_service`'s bus and name; values are GVariant text with types. */
    dbus_object(path: string, xml: string): void;
    dbus_reply(path: string, method: string, text: string): void;
    dbus_property(path: string, name: string, text: string, invalidate: boolean): void;
    /** `Method (args)` or `set Name value`, each call so far. */
    dbus_calls(path: string): string[];
}

/** The host functions that answer once: `name(...args, token, callback)`, through `request`. */
export interface Requests {
    pick: { args: [program: string, json: string]; result: JsonText };
    read_file: { args: [path: string, pick: string | null]; result: string | null };
    secret: { args: [name: string]; result: string | null };
    http: { args: [request: HttpRequest]; result: HttpAnswer };
    /** `args` as JSON text of a list; the values it answered. */
    dbus_call: {
        args: [proxy: HandleId, method: string, args: string];
        result: JsonText<unknown[]>;
    };
    dbus_set: { args: [proxy: HandleId, property: string, value: string]; result: null };
    service_call_async: { args: [name: string, method: string, args: unknown[]]; result: unknown };
    app_lookup: { args: [app_id: string]; result: AppEntry | null };
    // Tests' only.
    ipc_call: { args: [name: string, args: unknown[]]; result: unknown };
    ipc_run: { args: [command: string, args: unknown[]]; result: unknown };
    dbus_service: { args: []; result: DBusService };
}

/** A failed call, as an `err` answer or a `failed` event carries it; host.js gives it its class. */
export interface Failure {
    name: string;
    message: string;
    /** A short text to show: "Secrets were required", not the whole message. */
    reason: string;
}

/** How a request or an opening answers, on the callback before any event. */
export type Answer<T> = ['ok', T] | ['err', Failure];

/**
 * The end of a stream: why, if it failed, and a process's exit status (127 when its program wasn't
 * found) and the last 4 KB of its stderr, in whole lines; `''` for a socket.
 */
export interface StreamEnd {
    error: string | null;
    status: number | null;
    stderr: string;
}

/** A process's or a Unix socket's reports: its output in batches of lines, then its end. */
export type StreamEvent = ['lines', string] | ['ended', StreamEnd];

/** A WebSocket's reports: each message's text with the id found in it, then its end. */
export type WebSocketEvent =
    | ['message', { text: string; id: number | string | null }]
    | ['ended', { error: string | null }];

/** A timer's one report, as it fires. */
export type TimerEvent = ['ended', null];

/** A request to an IPC handler or command, answered with `ipc_reply(request, ...)`. */
export type IpcEvent = ['call', { request: number; args: unknown[] }];

/** An output, as the app describes it; one that's gone has only its connector. */
export interface Output {
    connector: string;
    make: string;
    model: string;
    description: string;
}

/** What the app asks of the bars (app/bars.rs). */
export type BarsEvent =
    | ['outputs', Output[]]
    | ['build', { key: string; bar: string; output: Output }]
    | ['unbuild', { key: string }]
    // The keys of the bars hidden now (`main@DP-1`).
    | ['hidden', string[]];

/**
 * The host functions that open something: `name(...args, token, callback)`, through `open`. Each
 * reports `events` once it has answered (a proxy's first `properties` come before).
 */
export interface Openings {
    socket: { args: [path: string]; events: StreamEvent };
    websocket: {
        args: [
            url: string,
            headers: Record<string, string>,
            protocols: string[],
            max_message_bytes: number,
            request_id: string,
        ];
        events: WebSocketEvent;
    };
    /** All the properties each time; a signal's name and arguments. */
    dbus_proxy: {
        args: [bus: string, name: string, path: string, iface: string];
        events:
            | ['properties', JsonText<Record<string, unknown>>]
            | ['signal', JsonText<[string, unknown[]]>];
    };
    /** Whether the name has an owner, first when known. */
    dbus_watch_name: { args: [bus: string, name: string]; events: ['owner', boolean] };
    /** The tree, picked; or why the pick failed. */
    dbus_objects: {
        args: [bus: string, name: string, path: string, pick: string | null];
        events: ['tree', JsonText] | ['failed', Failure];
    };
}

/**
 * The host functions that return a handle at once: `name(...args, callback)`, through `subscribe`.
 * Each reports `events`.
 */
export interface Subscriptions {
    timeout: { args: [ms: number]; events: TimerEvent };
    timeout_seconds: { args: [seconds: number]; events: TimerEvent };
    idle: { args: [priority: 'before_draw' | 'low']; events: TimerEvent };
    /** Each wake from suspend (logind's `PrepareForSleep(false)`); none without a system bus. */
    resumes: { args: []; events: ['resumed', null] };
    watch_file: { args: [path: string]; events: ['changed', null] };
    /** Without `input`, the child's stdin is empty rather than a pipe for `write`. */
    spawn: {
        args: [argv: string[], env: Record<string, string>, input: boolean];
        events: StreamEvent;
    };
    /** The event's payload, which depends on the event (events.rs). */
    connect: { args: [widget: HandleId, event: string]; events: ['event', unknown] };
    /** Each snapshot's changes, lists first. */
    service_open: {
        args: [name: string];
        events: [
            'update',
            { lists: import('./service.js').ListChange[]; values: Record<string, unknown> },
        ];
    };
    ipc_on: { args: [name: string]; events: IpcEvent };
    ipc_command: { args: [command: string]; events: IpcEvent };
    // The app's; answers no handle.
    place_bars: { args: []; events: BarsEvent };
    // Tests' only.
    serve: { args: [path: string]; events: ['line', string] };
}

type Called<T extends Record<string, { args: unknown[] }>, Tail extends unknown[], Result> = {
    [N in keyof T]: (...args: [...T[N]['args'], ...Tail]) => Result;
};

/** The host object, as host.js holds it. */
export type Host = Functions &
    Called<Requests, [token: Token, callback: CallbackId], void> &
    Called<Openings, [token: Token, callback: CallbackId], void> &
    Called<Subscriptions, [callback: CallbackId], HandleId>;
