// shot: bar
import { check, exec, poll, w } from 'lunebar';

// A widget of your own: build_status(command) takes its program as an argument.
const build_status = w.define('build_status', {
    content: [check.command],
    options: {},
    render([command]) {
        const failing = poll(30, async () => Number((await exec(command)).stdout), { init: 0 });
        return w.row(
            [w.icon('dialog-warning-symbolic'), w.label(() => `${failing.get()} failing`)],
            {
                tone: () => (failing.get() > 0 ? 'danger' : 'success'),
            },
        );
    },
});

export default [build_status(['echo', '2']), build_status(['echo', '0'])];
