// shot: panel
import { state, w } from 'lunebar';

const online = state(true);
export default w.column([
    w.switch(online),
    w.show(
        online,
        w.label('Connected', { tone: 'success' }),
        w.label('Offline', { tone: 'danger' }),
    ),
]);
