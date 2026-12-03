// A tiny stand-in for Home Assistant's WebSocket API, for testing the service.
import GLib from 'gi://GLib';
import Soup from 'gi://Soup?version=3.0';

export function startMockHa(port, token) {
    const states = new Map([
        ['light.desk', {entity_id: 'light.desk', state: 'off', attributes: {friendly_name: 'Desk lamp'}}],
        ['light.living_room', {entity_id: 'light.living_room', state: 'on', attributes: {friendly_name: 'Living room'}}],
        ['sensor.washer_time_remaining', {entity_id: 'sensor.washer_time_remaining', state: '42', attributes: {friendly_name: 'Washer'}}],
        ['sensor.not_watched', {entity_id: 'sensor.not_watched', state: 'x', attributes: {}}],
    ]);
    const server = new Soup.Server();
    const conns = new Set();
    server.add_websocket_handler('/api/websocket', null, null, (_s, _m, _p, conn) => {
        conns.add(conn);
        const subs = [];   // [id, entity ids]
        const send = o => conn.send_text(JSON.stringify(o));
        const changed = (id, to) => {
            for (const [sid, ids] of subs)
                if (ids.includes(id)) send({id: sid, type: 'event', event: {variables: {trigger: {entity_id: id, to_state: to}}}});
        };
        conn.connect('message', (_c, _t, bytes) => {
            const m = JSON.parse(new TextDecoder().decode(bytes.toArray()));
            if (m.type === 'auth')
                return send(m.access_token === token ? {type: 'auth_ok'} : {type: 'auth_invalid', message: 'bad token'});
            if (m.type === 'subscribe_trigger') { subs.push([m.id, m.trigger.entity_id]); return send({id: m.id, type: 'result', success: true, result: null}); }
            if (m.type === 'get_states') return send({id: m.id, type: 'result', success: true, result: [...states.values()]});
            if (m.type === 'call_service') {
                const s = states.get(m.target.entity_id);
                if (!s) return send({id: m.id, type: 'result', success: false, error: {code: 'not_found', message: `Entity ${m.target.entity_id} not found`}});
                s.state = s.state === 'on' ? 'off' : 'on';
                send({id: m.id, type: 'result', success: true, result: {}});
                return changed(s.entity_id, s);
            }
        });
        conn.connect('closed', () => conns.delete(conn));
        send({type: 'auth_required'});
        // The washer counts down every 300 ms.
        const t = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 300, () => {
            if (!conns.has(conn)) return GLib.SOURCE_REMOVE;
            const s = states.get('sensor.washer_time_remaining');
            s.state = String(Number(s.state) - 1);
            changed(s.entity_id, s);
            return GLib.SOURCE_CONTINUE;
        });
    });
    server.listen_local(port, 0);
    return {dropAll: () => { for (const c of conns) c.close(Soup.WebsocketCloseCode.GOING_AWAY, null); }};
}
