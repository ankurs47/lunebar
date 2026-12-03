// A custom Lunebar service: Home Assistant over its WebSocket API.
//
// Shape (the same as built-in services):
//   ha.available              boolean property, notifies on change
//   ha.entities               Gio.ListModel of Entity objects, one per watched entity
//   ha.entity(id)             the Entity with that id, or null
//   await ha.toggle(id)       async; throws if Home Assistant refuses
//   await ha.call(domain, service, target, data)
//
// Each Entity is a live GObject: `state`, `name` and `attributes` notify individually, so a
// widget showing one light's state isn't woken by another light changing.

import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Gio from 'gi://Gio';
import Soup from 'gi://Soup?version=3.0';

Gio._promisify(Soup.Session.prototype, 'websocket_connect_async');

const RW = GObject.ParamFlags.READWRITE;

export const Entity = GObject.registerClass({
    GTypeName: 'HaEntity',
    Properties: {
        'id': GObject.ParamSpec.string('id', null, null, RW | GObject.ParamFlags.CONSTRUCT_ONLY, ''),
        'name': GObject.ParamSpec.string('name', null, null, RW, ''),
        'state': GObject.ParamSpec.string('state', null, null, RW, ''),
        'attributes': GObject.ParamSpec.jsobject('attributes', null, null, RW),
    },
}, class Entity extends GObject.Object {
    get domain() { return this.id.split('.')[0]; }
    get on() { return this.state === 'on'; }

    // Sets only what changed, so unchanged properties don't notify.
    _update(s) {
        const name = s.attributes?.friendly_name ?? this.id;
        if (this.name !== name) this.name = name;
        if (this.state !== s.state) this.state = s.state;
        this.attributes = s.attributes ?? {};
    }
});

export const HomeAssistant = GObject.registerClass({
    GTypeName: 'HaService',
    Properties: {
        'available': GObject.ParamSpec.boolean('available', null, null, GObject.ParamFlags.READABLE, false),
        'entities': GObject.ParamSpec.object('entities', null, null, GObject.ParamFlags.READABLE, Gio.ListModel),
    },
}, class HomeAssistant extends GObject.Object {
    /**
     * @param {object} opts
     * @param {string} opts.url    ws://host:8123/api/websocket
     * @param {string} opts.token  a long-lived access token
     * @param {string[]} opts.watch entity ids to follow; filtering at the source keeps traffic small
     */
    constructor({url, token, watch}) {
        super();
        this._url = url;
        this._token = token;
        this._watch = [...watch].sort();
        this._store = new Gio.ListStore({item_type: Entity});
        this._byId = new Map();
        this._pending = new Map();   // request id -> {resolve, reject}
        this._nextId = 1;
        this._subscription = 0;
        this._available = false;
        this._backoff = 1;
        this._retrySource = 0;
        this._session = new Soup.Session();
        this._decoder = new TextDecoder();
        this._connect();
    }

    get available() { return this._available; }
    get entities() { return this._store; }
    entity(id) { return this._byId.get(id) ?? null; }

    async toggle(id) {
        await this.call(id.split('.')[0], 'toggle', {entity_id: id});
    }

    async call(domain, service, target, data = {}) {
        return this._request({type: 'call_service', domain, service, target, service_data: data});
    }

    // Closes the connection for good (not needed with restart-on-change, but tidy).
    stop() {
        this._stopped = true;
        if (this._retrySource) GLib.source_remove(this._retrySource);
        this._conn?.close(Soup.WebsocketCloseCode.NORMAL, null);
    }

    // --- connection ---------------------------------------------------------------------------

    async _connect() {
        try {
            const msg = Soup.Message.new('GET', this._url);
            this._conn = await this._session.websocket_connect_async(msg, null, [], GLib.PRIORITY_DEFAULT, null);
            // get_states can be large; libsoup's default limit is 128 KiB.
            this._conn.max_incoming_payload_size = 16 * 1024 * 1024;
            this._conn.connect('message', (_c, type, bytes) => this._onMessage(type, bytes));
            this._conn.connect('closed', () => this._onClosed());
        } catch (e) {
            console.warn(`home-assistant: connect failed: ${e.message}`);
            this._scheduleReconnect();
        }
    }

    _onClosed() {
        this._conn = null;
        this._setAvailable(false);
        for (const {reject} of this._pending.values()) reject(new Error('home-assistant: connection closed'));
        this._pending.clear();
        if (!this._stopped) this._scheduleReconnect();
    }

    _scheduleReconnect() {
        const delay = this._backoff;
        this._backoff = Math.min(this._backoff * 2, 60);
        this._retrySource = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, delay, () => {
            this._retrySource = 0;
            this._connect();
            return GLib.SOURCE_REMOVE;
        });
    }

    // --- protocol -----------------------------------------------------------------------------

    _send(payload) {
        this._conn.send_text(JSON.stringify(payload));
    }

    _request(payload) {
        if (!this._conn) return Promise.reject(new Error('home-assistant: not connected'));
        const id = this._nextId++;
        return new Promise((resolve, reject) => {
            this._pending.set(id, {resolve, reject});
            this._send({id, ...payload});
        });
    }

    _onMessage(type, bytes) {
        if (type !== Soup.WebsocketDataType.TEXT) return;
        const msg = JSON.parse(this._decoder.decode(bytes.toArray()));
        switch (msg.type) {
        case 'auth_required':
            this._send({type: 'auth', access_token: this._token});
            break;
        case 'auth_ok':
            this._backoff = 1;
            this._onAuthenticated().catch(e => console.warn(`home-assistant: ${e.message}`));
            break;
        case 'auth_invalid':
            console.warn(`home-assistant: ${msg.message}`);
            this._conn.close(Soup.WebsocketCloseCode.POLICY_VIOLATION, null);
            break;
        case 'result': {
            const p = this._pending.get(msg.id);
            if (!p) break;
            this._pending.delete(msg.id);
            if (msg.success) p.resolve(msg.result);
            else p.reject(new Error(`home-assistant: ${msg.error?.message ?? 'request failed'}`));
            break;
        }
        case 'event':
            if (msg.id === this._subscription) this._onTrigger(msg.event.variables.trigger);
            break;
        }
    }

    async _onAuthenticated() {
        // Subscribe first, then take a snapshot: Home Assistant answers in order on one socket,
        // so an event sent before the snapshot is already in it, and any later one is newer.
        this._subscription = this._nextId;
        await this._request({type: 'subscribe_trigger', trigger: {platform: 'state', entity_id: this._watch}});
        const states = await this._request({type: 'get_states'});
        const watched = new Set(this._watch);
        for (const s of states)
            if (watched.has(s.entity_id)) this._upsert(s);
        this._setAvailable(true);
    }

    _onTrigger(t) {
        if (t.to_state) this._upsert(t.to_state);
        else this._remove(t.entity_id);
    }

    // --- state ----------------------------------------------------------------------------------

    _upsert(s) {
        let e = this._byId.get(s.entity_id);
        if (!e) {
            e = new Entity({id: s.entity_id});
            this._byId.set(e.id, e);
            this._store.append(e);
        }
        e._update(s);
    }

    _remove(id) {
        const e = this._byId.get(id);
        if (!e) return;
        this._byId.delete(id);
        const [found, pos] = this._store.find(e);
        if (found) this._store.remove(pos);
    }

    _setAvailable(v) {
        if (this._available === v) return;
        this._available = v;
        this.notify('available');
    }
});
