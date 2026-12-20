// shot: none
import { spawn, w } from 'lunebar';

export default w.icon_button('applications-system-symbolic', {
    tooltip: 'Settings',
    on_click: () => spawn(['gnome-control-center']),
});
