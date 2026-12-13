#!/bin/bash
# CSS loading and hot reload (#27) inside headless Sway:
#   tools/bench/run.sh tests/smoke/styles.sh target/debug
# A bar with no fixed height takes its content's, so CSS `min-height` shows in its exclusive zone.
# shellcheck source=lib.sh
source "$(dirname "$0")/lib.sh"
lunebar=$1/lunebar
out=$(outputs | head -1)

config=$(mktemp -d)
trap 'stop; rm -rf "$log" "$config"' EXIT
dir=$config/lunebar
mkdir -p "$dir/themes/tall"

height_css() { echo "window.bar > box { min-height: $1px; }"; }

# Sizes the bar from the base's --radius-lg (12px): 60 with the base, 20 without it.
radius_css='window.bar > box { min-height: calc(var(--radius-lg, 4px) * 5); }'

scenario="style.css loads without being named, and sees the base's custom properties"
echo "export default { bars: { main: {} } };" >"$dir/init.js"
echo "$radius_css" >"$dir/style.css"
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 60 60
ok

scenario="a theme from themes/ sizes the bar, through a file it imports"
cat >"$dir/init.js" <<EOF
export default { theme: 'tall', bars: { main: {} } };
EOF
rm "$dir/style.css"
echo '@import "size.css";' >"$dir/themes/tall/theme.css"
height_css 40 >"$dir/themes/tall/size.css"
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 40 40
first=$pid
ok

scenario="saving the imported file restyles the bar in place"
height_css 50 >"$dir/themes/tall/size.css"
expect "$out" 50 50
[ "$pid" = "$first" ] || fail "the bar restarted ($scenario)"
ok

scenario="an atomic save restyles it too"
height_css 44 >"$dir/themes/tall/size.css.new"
mv "$dir/themes/tall/size.css.new" "$dir/themes/tall/size.css"
expect "$out" 44 44
ok

scenario="a broken edit keeps the previous styles and logs where"
printf 'window.bar > box {\n  min-height: 60px;\n  colr: red;\n}\n' >"$dir/themes/tall/size.css"
for _ in $(seq 25); do
    grep -q "themes/tall/size.css:3" "$log" && break
    sleep 0.2
done
grep -q "themes/tall/size.css:3" "$log" || fail "no error at size.css:3 ($scenario)"
expect "$out" 44 44
alive
echo "ok: $scenario"

scenario="fixing it applies it"
height_css 36 >"$dir/themes/tall/size.css"
expect "$out" 36 36
alive
echo "ok: $scenario"

scenario="creating style.css applies it above the theme"
height_css 48 >"$dir/style.css"
expect "$out" 48 48
ok

scenario="removing it goes back to the theme"
rm "$dir/style.css"
expect "$out" 36 36
[ "$pid" = "$first" ] || fail "the bar restarted ($scenario)"
ok

scenario="base_style: false leaves the theme and style.css"
cat >"$dir/init.js" <<EOF
export default { base_style: false, bars: { main: {} } };
EOF
echo "$radius_css" >"$dir/style.css"
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 20 20
ok

scenario="a seed set on the bar re-derives a derived value there"
cat >"$dir/init.js" <<EOF
export default { base_style: false, bars: { main: {} } };
EOF
cat >"$dir/style.css" <<'CSS'
/* The theme contract (#270): a derived --_* computed on each context root takes a seed overridden
   there, not the value computed at :root. Without re-derivation this bar is 4px. */
:root, window.bar, popover.dropdown, .section {
  --_space: var(--space, 4px);
}
window.bar {
  --space: 12px;
}
window.bar > box {
  min-height: var(--_space);
}
CSS
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 12 12
ok
