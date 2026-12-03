import GObject from 'gi://GObject';
import Gdk from 'gi://Gdk?version=4.0';
import Lb from 'gi://Lb';

// 1. GTK's own interface with a double-returning vfunc
const P = GObject.registerClass({ Implements: [Gdk.Paintable] }, class P extends GObject.Object {
    vfunc_get_intrinsic_aspect_ratio() { return 1.5; }
});
print(`1. Gdk.Paintable.get_intrinsic_aspect_ratio from C: ${new P().get_intrinsic_aspect_ratio()}  (expect 1.5)`);

// 2. Vala abstract method returning double
const R = GObject.registerClass({ Implements: [Lb.Ratio] }, class R extends GObject.Object {
    vfunc_ratio() { return 2.25; }
});
print(`2. Vala abstract method via interface:       ${Lb.Probe2.ratio_via_iface(new R())}  (expect 2.25)`);

// 3. Vala property getter vfunc, minimal JS class: no JS getter, no ParamSpec.override
try {
    const B = GObject.registerClass({ Implements: [Lb.BatterySource] }, class B extends GObject.Object {
        vfunc_get_available() { return true; }
        vfunc_get_percent() { return 73; }
    });
    print(`3. minimal JS class, percent via iface:      ${Lb.Probe2.percent_via_iface(new B())}  (expect 73)`);
} catch (e) { print(`3. minimal JS class failed to register: ${e.message}`); }

// 4. Interface implemented in Vala, called from JS and from Vala
const vb = new Lb.ValaBattery();
print(`4. Vala implementation: from JS ${vb.get_percent()}, from Vala ${Lb.Probe2.percent_via_iface(vb)}  (expect 64)`);
