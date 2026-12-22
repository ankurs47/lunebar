// The dummy world every docs screenshot is taken in: one consistent set of fake daemons, so the
// pictures show plausible values and nothing of the machine they were taken on.
import { host } from 'lunebar:/lunebar/core/host.js';

// Saturday 14 March 2026, 09:41 UTC (shots.sh runs in UTC): the clock the bar sees, so a screenshot
// doesn't change with the day it was taken.
const NOW = Date.UTC(2026, 2, 14, 9, 41, 0);

function freeze_clock() {
    const Real = Date;
    class Frozen extends Real {
        /** @param {any[]} args */
        constructor(...args) {
            // @ts-expect-error a spread into Date's overloaded constructor
            super(...(args.length > 0 ? args : [NOW]));
        }

        static now() {
            return NOW;
        }
    }
    globalThis.Date = /** @type {DateConstructor} */ (
        /** @type {unknown} the one change: no arguments means NOW */ (Frozen)
    );
}

const GIB = 2 ** 30;

export function install() {
    freeze_clock();
    host.fake_service('compositor', {
        caps: ['workspaces', 'windows'],
        workspaces: [
            { id: '1', index: 1, name: 'web', output: 'DP-1', active: false },
            { id: '2', index: 2, name: 'code', output: 'DP-1', active: true, focused: true },
            { id: '3', index: 3, name: 'chat', output: 'DP-1', urgent: true },
            { id: '4', index: 4, output: 'DP-1' },
        ],
        windows: [
            { id: 'w1', title: 'Lunebar docs — Firefox', app_id: 'firefox', workspace: '1' },
            { id: 'w2', title: 'init.js — Code', app_id: 'code', workspace: '2', focused: true },
            { id: 'w3', title: 'cargo build', app_id: 'foot', workspace: '2' },
            {
                id: 'w4',
                title: 'Team chat',
                app_id: 'org.telegram.desktop',
                workspace: '3',
                urgent: true,
            },
        ],
    });
    host.fake_apps([
        { id: 'firefox', name: 'Firefox', icon: 'web-browser', wm_class: 'firefox', actions: [] },
        {
            id: 'code',
            name: 'Code',
            icon: 'accessories-text-editor',
            wm_class: 'code',
            actions: [],
        },
        { id: 'foot', name: 'Foot', icon: 'utilities-terminal', wm_class: 'foot', actions: [] },
    ]);
    host.fake_service('battery', {
        on_battery: true,
        display: { id: '/display', kind: 'battery', percent: 54, state: 'discharging', rate: 9.5 },
        devices: [
            { id: '/mouse', kind: 'mouse', name: 'MX Master', percent: 80, state: 'discharging' },
            {
                id: '/kbd',
                kind: 'keyboard',
                name: 'Keychron K3',
                percent: 15,
                state: 'discharging',
            },
        ],
    });
    host.fake_service('power', {
        logind: true,
        profile: 'balanced',
        profiles: ['power-saver', 'balanced', 'performance'],
    });
    host.fake_service('audio', {
        available: true,
        default_sink: 'speakers',
        default_source: 'mic',
        sinks: [
            { id: 'speakers', name: 'Built-in Speakers', volume: 55 },
            { id: 'headphones', name: 'WH-1000XM4', volume: 30 },
        ],
        sources: [{ id: 'mic', name: 'Internal Microphone', volume: 70 }],
        streams: [
            {
                id: 5,
                app: 'Firefox',
                app_id: 'firefox',
                title: 'Lofi Beats',
                volume: 80,
                device: 'speakers',
            },
            {
                id: 6,
                app: 'Spotify',
                app_id: 'spotify',
                title: 'Evening Mix',
                volume: 45,
                device: 'speakers',
            },
        ],
        recordings: [],
    });
    host.fake_service('network', {
        state: 'connected',
        connectivity: 'full',
        primary: '/AC/1',
        links: [
            {
                id: '/AC/1',
                kind: 'wifi',
                name: 'Home',
                device: 'wlan0',
                strength: 72,
                addresses: ['192.168.1.20/24'],
                gateway: '192.168.1.1',
                dns: ['1.1.1.1'],
                hw_address: 'AA:BB:CC:DD:EE:FF',
            },
        ],
        networks: [
            { ssid: 'Home', strength: 72, security: 'wpa2', band: '5', active: true, known: true },
            { ssid: 'Cafe Aroma', strength: 80, security: 'open', band: '2.4' },
            { ssid: 'Neighbour', strength: 40, security: 'wpa3', band: '5' },
        ],
        connections: [
            { id: 'u-home', name: 'Home', kind: 'wifi', active: true },
            { id: 'u-work', name: 'Work VPN', kind: 'vpn' },
        ],
    });
    host.fake_service('bluetooth', {
        powered: true,
        devices: [
            {
                id: '00:11:22:33:44:55',
                name: 'WH-1000XM4',
                icon: 'audio-headset',
                paired: true,
                trusted: true,
                connected: true,
                battery: 80,
            },
            { id: '00:11:22:33:44:66', name: 'MX Master 3', icon: 'input-mouse', paired: true },
            { id: '00:11:22:33:44:77', name: 'Kitchen Speaker', icon: 'audio-card' },
        ],
    });
    host.fake_service('media', {
        players: [
            {
                id: 'spotify',
                name: 'Spotify',
                status: 'playing',
                title: 'Evening Mix',
                artist: 'The Dummy Band',
                album: 'Placeholder Sessions',
            },
        ],
    });
    host.fake_service('brightness', {
        displays: [
            {
                id: 'backlight:intel',
                name: 'Built-in display',
                kind: 'backlight',
                level: 70,
                output: 'eDP-1',
            },
            { id: 'ddc:6', name: 'DELL U2723QE', kind: 'ddc', level: 45, output: 'DP-1' },
        ],
    });
    host.fake_service('system', {
        cpu: 23,
        cpu_history: [12, 18, 15, 30, 42, 38, 55, 48, 30, 23],
        cpu_model: 'AMD Ryzen 7 5800X',
        threads: 16,
        memory: {
            total: 32 * GIB,
            available: 21 * GIB,
            cached: 6 * GIB,
            swap_total: 8 * GIB,
            swap_free: 8 * GIB,
        },
        load: [1.5, 1.25, 1],
        // The system dropdown's; the power menu reads /proc/uptime, which shots.sh fixes to the same.
        uptime: 93_600,
    });
    host.fake_service('sensors', {
        readings: [
            {
                id: 'k10temp/temp1',
                chip: 'k10temp',
                label: 'Tctl',
                kind: 'temperature',
                value: 52,
                high: null,
                critical: 95,
            },
            {
                id: 'amdgpu/temp1',
                chip: 'amdgpu',
                label: 'GPU',
                kind: 'temperature',
                value: 47,
                high: null,
                critical: 100,
            },
            { id: 'nct6798/fan1', chip: 'nct6798', label: 'CPU fan', kind: 'fan', value: 1148 },
        ],
    });
    host.fake_service('tray', {
        items: [
            {
                id: ':1.5/StatusNotifierItem',
                title: 'Chat',
                icon: 'user-available',
                has_menu: true,
            },
            { id: ':1.9/StatusNotifierItem', title: 'Sync', icon: 'view-refresh' },
        ],
        menus: {
            ':1.5/StatusNotifierItem': [
                { id: 1, label: 'Mute notifications', toggle: 'check', checked: true },
                {
                    id: 2,
                    label: 'Set status',
                    icon: 'go-next',
                    children: [
                        { id: 5, label: 'Available' },
                        { id: 6, label: 'Away' },
                    ],
                },
                { id: 3, separator: true },
                { id: 4, label: 'Quit' },
            ],
        },
    });
}
