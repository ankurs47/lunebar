// shot: panel
import { icon, state, w } from 'lunebar';

export default w.column([
    w.meter(icon.cpu, state(23), { label: 'CPU' }),
    w.meter(icon.memory, state(81), { label: 'Memory' }),
    w.meter(icon.battery(12), state(12), { label: 'Battery', levels: { warning: 30, danger: 15 } }),
]);
