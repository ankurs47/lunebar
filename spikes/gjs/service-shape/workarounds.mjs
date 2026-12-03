import GObject from 'gi://GObject';
import Lb from 'gi://Lb';

const O = GObject.registerClass({ Implements: [Lb.OutRatio] }, class O extends GObject.Object {
    vfunc_ratio() { return 2.25; }   // GJS returns out-parameters as the function's return value
});
print(`out-parameter:            ${Lb.Probe3.ratio_via_out(new O())}  (expect 2.25)`);

const B = GObject.registerClass({ Implements: [Lb.BatterySource],
    Properties: { available: GObject.ParamSpec.override('available', Lb.BatterySource),
                  percent: GObject.ParamSpec.override('percent', Lb.BatterySource) } },
  class B extends GObject.Object { get available() { return true; } get percent() { return 73.5; } });
print(`property read by name:    ${Lb.Probe3.double_prop(new B(), 'percent')}  (expect 73.5)`);
