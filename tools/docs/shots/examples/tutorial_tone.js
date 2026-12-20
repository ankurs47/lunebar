// shot: bar
import { exec, poll, w } from 'lunebar';

const failing = poll(30, async () => Number((await exec(['echo', '2'])).stdout), { init: 0 });
export default w.row(
    [w.icon('dialog-warning-symbolic'), w.label(() => `${failing.get()} failing`)],
    { tone: () => (failing.get() > 0 ? 'danger' : 'success') },
);
