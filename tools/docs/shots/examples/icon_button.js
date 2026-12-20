// shot: panel
import { icon, w } from 'lunebar';

export default w.row(
    [icon.close, 'view-refresh-symbolic', 'preferences-system-symbolic'].map((i) =>
        w.icon_button(i, { tooltip: 'Action', on_click() {} }),
    ),
);
