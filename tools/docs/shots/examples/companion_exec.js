// shot: bar
import { exec, poll, w } from 'lunebar';

// A one-shot program, run again every minute: it prints, the bar shows.
const updates = poll(60, async () => (await exec(['echo', '12'])).stdout.trim(), { init: '…' });
export default w.row([
    w.icon('software-update-available-symbolic'),
    w.label(() => `${updates.get()} updates`),
]);
