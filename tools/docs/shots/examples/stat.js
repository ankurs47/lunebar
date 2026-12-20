// shot: panel
import { w } from 'lunebar';

export default w.row([
    w.stat('CPU', '23%', { detail: '16 threads', progress: 23 }),
    w.stat('Memory', '11 GB', { detail: 'of 32 GB', progress: 34 }),
]);
