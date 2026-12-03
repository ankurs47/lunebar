import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Gio from 'gi://Gio';
import Lb from 'gi://Lb';

const loop = new GLib.MainLoop(null, false);
const bt = Lb.Bluetooth.get_default();
bt.add('AA:01', 'Headphones'); bt.add('AA:02', 'Mouse');

// 1. Async Vala method -> Promise
Gio._promisify(Lb.Bluetooth.prototype, 'connect_device', 'connect_device_finish');
// 2. List model from JS, with per-item property notifications
bt.devices.connect('items-changed', (_m, pos, removed, added) => print(`items-changed at ${pos}: -${removed} +${added}`));
const first = bt.devices.get_item(0);
first.connect('notify::connected', d => print(`notify: ${d.name} connected=${d.connected}`));
bt.connect('notify::powered', () => print(`notify: powered=${bt.powered}`));

// 3. A JS class implementing the Vala interface, read by Vala code
const MyBattery = GObject.registerClass({
    Implements: [Lb.BatterySource],
    Properties: {
        available: GObject.ParamSpec.override('available', Lb.BatterySource),
        percent: GObject.ParamSpec.override('percent', Lb.BatterySource),
    },
}, class MyBattery extends GObject.Object {
    get available() { return true; }
    get percent() { return 73; }
    vfunc_get_available() { return true; }
    vfunc_get_percent() { return 73; }
});

(async () => {
    try {
        bt.set_power(true);
        print(`devices: ${[...bt.devices].map(d => `${d.id}=${d.name}`).join(', ')}`);
        await bt.connect_device('AA:01');
        print('await connect_device(AA:01) resolved');
        try { await bt.connect_device('ZZ:99'); } catch (e) { print(`await connect_device(ZZ:99) threw: ${e.message}`); }
        bt.add('AA:03', 'Keyboard');
        print(`Vala reading a JS-implemented BatterySource: ${Lb.BatteryReader.describe(new MyBattery())}`);
    } catch (e) { logError(e); }
    loop.quit();
})();
loop.run();
