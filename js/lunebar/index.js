// The JS layer config code imports as 'lunebar' (api.md): named exports, so a file imports what it
// uses (`import { w, svc, state } from 'lunebar'`), or all of it (`import * as bar from 'lunebar'`).
// Built-ins live in `../builtins/` and import only `./api.js`, joining `w` here before config code
// runs.
export * from './api.js';

import * as builtins from '../builtins/all.js';
import { add_builtins } from './widgets/index.js';

export { dropdowns } from '../builtins/dropdowns.js';

add_builtins(builtins);
