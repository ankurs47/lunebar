// What `lunebar --test <file>` runs (architecture.md, "Tests per layer"): the test module, then the
// exit status: 0 when it finishes, 1 when it throws, or what it passes to `host.exit` (77 skips).
import './console.js';
import { host } from './host.js';
import { info } from './paths.js';

import(/** @type {string} */ (info.test_file)).then(
    () => host.exit(0),
    (e) => {
        const text =
            e instanceof Error ? `${e.name}: ${e.message}\n${e.stack ?? ''}`.trimEnd() : String(e);
        host.print(text, true);
        host.exit(1);
    },
);
