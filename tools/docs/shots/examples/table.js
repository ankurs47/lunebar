// shot: panel
import { w } from 'lunebar';

export default w.table(
    [
        ['Process', 'CPU', 'Memory'],
        ['firefox', '12%', '1.4 GB'],
        ['code', '8%', '980 MB'],
        ['foot', '1%', '64 MB'],
    ],
    { columns: 3, keys: true },
);
