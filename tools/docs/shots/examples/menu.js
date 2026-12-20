// shot: dropdown menu
import { w } from 'lunebar';

export default w.menu(
    'view-more-symbolic',
    [
        { label: 'Reload config', run() {} },
        { label: 'Open config folder', run() {} },
    ],
    { name: 'menu' },
);
