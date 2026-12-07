// What `lunebar check` runs (config.md, "Validation and lunebar check"): loads the config folder's
// init.js as a reload would, without showing bars, prints its errors on stderr, and exits 0 when
// it loads.
import './console.js';
import { host } from './host.js';
import { configure, load_error_text } from './load.js';
import { info } from './paths.js';

const user = `${info.config_dir}/init.js`;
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
