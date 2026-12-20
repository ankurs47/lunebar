// shot: panel
import { w } from 'lunebar';

const values = [12, 18, 15, 30, 42, 38, 55, 48, 60, 52, 44, 58, 70, 64, 50, 46, 40, 52, 61, 57];
export default w.column(
    [w.graph(values, { kind: 'area', max: 100 }), w.graph(values, { kind: 'bars', max: 100 })],
    { gap: 'md' },
);
