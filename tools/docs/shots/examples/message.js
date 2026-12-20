// shot: panel
import { w } from 'lunebar';

export default w.message({
    icon: 'dialog-information-symbolic',
    title: 'Build finished',
    body: 'cargo build completed in 41 s with no warnings.',
    time: '09:38',
    source: 'Terminal',
    actions: [{ label: 'Open', run() {} }],
});
