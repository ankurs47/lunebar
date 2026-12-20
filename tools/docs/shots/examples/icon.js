// shot: panel
import { icon, w } from 'lunebar';

export default w.row(
    [icon.wifi(80), icon.battery(54), icon.volume(30), icon.cpu, 'folder-symbolic'].map((i) =>
        w.icon(i, { size: 'lg' }),
    ),
    { gap: 'lg' },
);
