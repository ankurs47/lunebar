// shot: panel
import { icon, w } from 'lunebar';

// The badge sits over the bell's corner.
export default w.overlay([
    w.icon(icon.bell, { size: 'lg' }),
    w.label('3', { class: 'badge', halign: 'end', valign: 'start' }),
]);
