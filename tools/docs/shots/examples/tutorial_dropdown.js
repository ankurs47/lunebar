// shot: dropdown builds
import { exec, poll, w } from 'lunebar';

const failing = poll(30, async () => Number((await exec(['echo', '2'])).stdout), { init: 0 });
const jobs = [
    { id: 'lint', name: 'Lint', ok: true },
    { id: 'unit', name: 'Unit tests', ok: false },
    { id: 'e2e', name: 'End-to-end', ok: false },
];
export default w.row(
    [w.icon('dialog-warning-symbolic'), w.label(() => `${failing.get()} failing`)],
    {
        name: 'builds',
        tone: () => (failing.get() > 0 ? 'danger' : 'success'),
        dropdown: w.panel({
            title: 'Builds',
            subtitle: () => `${failing.get()} of 3 failing`,
            body: jobs.map((job) =>
                w.item({
                    title: job.name,
                    subtitle: job.ok ? 'Passing' : 'Failing',
                    tone: job.ok ? 'success' : 'danger',
                }),
            ),
        }),
    },
);
