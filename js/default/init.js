// The built-in default config, used when there is none or it fails at startup (config.md), and
// for the bars of a config that has no `bars`. The clock and workspaces come with the first
// built-ins (#31); until then each bar names its output.
/** @type {import('../lunebar/config.js').Config} */
export default {
    bars: {
        main: {
            height: 30,
            center: [({ output }) => output.connector],
        },
    },
};
