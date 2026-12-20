// shot: panel
import { w } from 'lunebar';

export default w.column([
    w.label('Always shown'),
    w.revealer(true, w.label('Revealed while its signal is true', { emphasis: 'dim' })),
]);
