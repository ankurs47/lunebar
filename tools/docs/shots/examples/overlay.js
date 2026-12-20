// shot: panel
import { w } from 'lunebar';

// The badge sits over the icon's corner.
export default w.overlay([
    w.icon('mail-unread-symbolic', { size: 'lg' }),
    w.label('3', { class: 'badge', halign: 'end', valign: 'start' }),
]);
