// shot: bar
import { follow, w } from 'lunebar';

// A program that keeps running and prints a JSON line whenever something changes. It could be
// written in any language; this one is a shell loop.
const printer = String.raw`while :; do echo '{"jobs": 3, "state": "printing"}'; sleep 5; done`;
const status = follow(['sh', '-c', printer], { parse: 'json', init: null });
export default w.row([
    w.icon('printer-symbolic'),
    w.label(() => `${status.get()?.jobs ?? 0} jobs`),
]);
