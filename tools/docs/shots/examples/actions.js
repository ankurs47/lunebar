// shot: panel
import { w } from 'lunebar';

export default w.actions([
    { label: 'Lock', icon: 'system-lock-screen-symbolic', run() {} },
    { label: 'Suspend', icon: 'media-playback-pause-symbolic', detail: 'Ctrl+S', run() {} },
    { label: 'Restart', icon: 'view-refresh-symbolic', run() {} },
]);
