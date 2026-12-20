// shot: bar
import { exec, poll, w } from 'lunebar';

// Every 30 s, ask a program. Here a stand-in that prints a number; yours could be a script that
// calls your CI.
const failing = poll(30, async () => Number((await exec(['echo', '2'])).stdout), { init: 0 });
export default w.label(() => `${failing.get()} failing`);
