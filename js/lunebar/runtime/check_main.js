// What `lunebar check` runs (config.md, "Validation and lunebar check"): loads the config folder's
// init.js as a reload would, without showing bars, prints its errors on stderr, and exits 0 when
// it loads.
import '../core/console.js';
import { host } from '../core/host.js';
import { configure, load_error_text, USER_CONFIG } from './load.js';

const user = USER_CONFIG;
if (!host.file_exists(user)) {
    host.print(`${user}: no such file`, true);
    host.exit(1);
} else {
    configure(user).then(
        () => host.exit(0),
        (e) => {
            host.print(load_error_text(e), true);
            host.exit(1);
        },
    );
}
