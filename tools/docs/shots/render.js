// Renders one docs example to a window for the screenshot script (tools/docs/shots.sh): the
// example's widgets on a bar, over the shipped styles and the dummy world (world.js), then opens
// the dropdown the example's first line asks for and leaves the window up until the script has
// taken its picture. Run by `lunebar --test` in headless Sway; needs LUNEBAR_SHOT (the example's
// path), LUNEBAR_SHOT_READY (a file written once the picture can be taken) and LUNEBAR_SHOT_DONE
// (a file the script writes when it has).
import { host } from 'lunebar:/lunebar/host.js';
import { needs_display, settle, wait } from '../../../tests/js/harness.js';
import { install } from './world.js';

needs_display();
install();
const { dropdown, env, read, sleep } = await import('lunebar');
const { bar_specs, build_content } = await import('lunebar:/lunebar/bars.js');

const path = env.LUNEBAR_SHOT;
const example = await import(path);
// "// shot: dropdown <name>" on the first line opens that dropdown; "// shot: bar" just shows it.
const [, mode, name] =
    /^\/\/ shot: (\w+)(?: (\w+))?/.exec((await read(path, { format: 'text' })) ?? '') ?? [];

const style_errors = host.load_styles(env.LUNEBAR_SHOT_CONFIG);
if (style_errors.length > 0) throw new Error(`styles: ${style_errors.join('; ')}`);
const sections = Array.isArray(example.default) ? example.default : [example.default];
const [spec] = bar_specs({ main: { height: 34, center: sections } });
const { widget } = build_content(spec, { connector: 'DP-1', make: '', model: '', description: '' });
host.test_window(widget.id);
await settle();
await wait(500);
if (mode === 'dropdown') {
    dropdown.open(name);
    await wait(1200);
}
host.write_file(env.LUNEBAR_SHOT_READY, 'ready');
while (host.read_text(env.LUNEBAR_SHOT_DONE) === null) await wait(100);
host.exit(0);
