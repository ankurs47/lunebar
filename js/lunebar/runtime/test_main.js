// What `lunebar --test <file>` runs (architecture.md, "Tests per layer"): the test module, then the
// exit status: 0 when it finishes, 1 when it throws, or what it passes to `host.exit` (77 skips).
import '../core/console.js';
import { host } from '../core/host.js';
import { info } from '../core/paths.js';
import { error_text } from '../core/report.js';

import(/** @type {string} */ (info.test_file)).then(
    () => host.exit(0),
    (e) => {
        host.print(error_text(e), true);
        host.exit(1);
    },
);
