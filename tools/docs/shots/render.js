// Renders one docs example to a window for the screenshot script (tools/docs/shots.sh): the
// example's widgets on a bar, over the shipped styles and the dummy world (world.js), then opens
// the dropdown the example's first line asks for ("// shot: bar", "// shot: dropdown <name>" or
// "// shot: panel") and leaves the window up until the script has taken its picture; the script
// gets that mode back in the READY file. Run by `lunebar --test` in headless Sway. Needs
// LUNEBAR_SHOT (the example's path), LUNEBAR_SHOT_CONFIG (a config folder with no style.css),
// LUNEBAR_SHOT_READY (a file written once the picture can be taken) and LUNEBAR_SHOT_DONE (a file
// the script writes when it has).
import { host } from 'lunebar:/lunebar/core/host.js';
import { needs_display, settle, wait } from '../../../tests/js/harness.js';
import { install } from './world.js';

needs_display();
install();
const { dropdown, env, w } = await import('lunebar');
const { bar_specs, build_content } = await import('lunebar:/lunebar/runtime/bars.js');

const {
    LUNEBAR_SHOT: path,
    LUNEBAR_SHOT_CONFIG: config,
    LUNEBAR_SHOT_READY: ready,
    LUNEBAR_SHOT_DONE: done,
} = env;
if (!path || !config || !ready || !done)
    throw new Error('LUNEBAR_SHOT, _CONFIG, _READY and _DONE must be set');
const example = await import(path);
// "// shot: dropdown <name>" on the first line opens that dropdown; "// shot: bar" just shows it.
const [, mode = '', name] = /^\/\/ shot: (\w+)(?: (\w+))?/.exec(host.read_text(path) ?? '') ?? [];

if (!['bar', 'dropdown', 'panel'].includes(mode) || (mode === 'dropdown' && !name))
    throw new Error(`${path}: its first line must be "// shot: bar", "dropdown <name>" or "panel"`);
const style_errors = host.load_styles(config);
if (style_errors.length > 0) throw new Error(`styles: ${style_errors.join('; ')}`);
// "panel": the example is a dropdown's content, opened from a button on the bar.
const sections =
    mode === 'panel'
        ? [
              w.icon_button('view-more-symbolic', {
                  name: 'demo',
                  tooltip: 'Demo',
                  dropdown: example.default,
              }),
          ]
        : Array.isArray(example.default)
          ? example.default
          : [example.default];
const [spec] = bar_specs({ main: { height: 34, center: sections } });
const { widget } = build_content(spec, { connector: 'DP-1', make: '', model: '', description: '' });
host.test_window(widget.id, 640, 34);
await settle();
await wait(500);
if (mode === 'dropdown' || mode === 'panel') {
    dropdown.open(mode === 'panel' ? 'demo' : name);
    await wait(1200);
}
host.write_file(ready, mode);
// A script that died leaves this running for a minute at most.
for (let waited = 0; host.read_text(done) === null; waited += 100) {
    if (waited > 60_000) throw new Error('the screenshot script never finished');
    await wait(100);
}
host.exit(0);
