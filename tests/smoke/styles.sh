#!/bin/bash
# CSS loading and hot reload (#27) inside headless Sway:
#   tools/bench/run.sh tests/smoke/styles.sh builddir
# A bar with no fixed height takes its content's, so CSS `min-height` shows in its exclusive zone.
# shellcheck source=lib.sh
source "$(dirname "$0")/lib.sh"
lunebar=$1/src/lunebar
out=$(outputs | head -1)

config=$(mktemp -d)
trap 'stop; rm -rf "$log" "$config"' EXIT
dir=$config/lunebar
mkdir "$dir"

height_css() { echo "window.bar > box { min-height: $1px; }"; }

# Sizes the bar from the base's --radius-lg (12px): 60 with the base, 20 without it.
radius_css='window.bar > box { min-height: calc(var(--radius-lg, 4px) * 5); }'

scenario="the config's CSS sees the base's custom properties"
echo "export default { style: ['style.css'], bars: { main: {} } };" >"$dir/init.js"
echo "$radius_css" >"$dir/style.css"
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 60 60
ok

scenario="an imported file sizes the bar, above the base"
cat >"$dir/init.js" <<EOF
export default { style: ['style.css'], bars: { main: {} } };
EOF
echo '@import "size.css";' >"$dir/style.css"
height_css 40 >"$dir/size.css"
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 40 40
first=$pid
ok

scenario="saving the imported file restyles the bar in place"
height_css 50 >"$dir/size.css"
expect "$out" 50 50
[ "$pid" = "$first" ] || fail "the bar restarted ($scenario)"
ok

scenario="an atomic save restyles it too"
height_css 44 >"$dir/size.css.new"
mv "$dir/size.css.new" "$dir/size.css"
expect "$out" 44 44
ok

scenario="a broken edit keeps the previous styles and logs where"
printf 'window.bar > box {\n  min-height: 60px;\n  colr: red;\n}\n' >"$dir/size.css"
for _ in $(seq 25); do
    grep -q "size.css:3" "$log" && break
    sleep 0.2
done
grep -q "size.css:3" "$log" || fail "no error at size.css:3 ($scenario)"
expect "$out" 44 44
alive
echo "ok: $scenario"

scenario="fixing it applies it"
height_css 36 >"$dir/size.css"
expect "$out" 36 36
alive
echo "ok: $scenario"

scenario="base_style: false leaves only the config's CSS"
cat >"$dir/init.js" <<EOF
export default { style: ['style.css'], base_style: false, bars: { main: {} } };
EOF
echo "$radius_css" >"$dir/style.css"
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 20 20
ok
