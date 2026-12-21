#!/bin/bash
# CSS loading and hot reload (#27) inside headless Sway:
#   tools/bench/run.sh tests/smoke/styles.sh target/debug/lunebar
# A bar with no fixed height takes its content's, so CSS `min-height` shows in its exclusive zone.
# shellcheck source=lib.sh
source "$(dirname "$0")/lib.sh"
lunebar=$(resolve_bin "${1:-}")
out=$(outputs | head -1)

config=$(mktemp -d)
trap 'stop; rm -rf "$log" "$config"' EXIT
dir=$config/lunebar
mkdir -p "$dir/themes/tall"

# The default theme pads the bar and draws its edge, so each sizing rule clears both and the bar's
# height is the min-height alone.
height_css() { echo "window.bar > box { min-height: $1px; padding: 0; border: none; }"; }

# Sizes the bar from the base's --radius-lg (12px): 60 with the base, 20 without it.
radius_css='window.bar > box { min-height: calc(var(--radius-lg, 4px) * 5); padding: 0; border: none; }'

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
logged "themes/tall/size.css:3"
expect "$out" 44 44
alive
echo "ok: $scenario"

scenario="a broken edit sends a desktop notification"
# The private bus has no notification daemon, so sending it is logged.
logged "can't show a notification"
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

# The primitives (#271) on a w.button in the bar, which the bar's button reset (`padding: 0;
# border: none`) would otherwise beat. A 40px label (past its line height): 60 with the size's
# padding, 50 with the outline's border, 40 if the reset wins or the variant reads an unset --tone.
cat >"$dir/style.css" <<'CSS'
window.bar > box { padding: 0; border: none; }
window.bar label { min-height: 40px; }
:root { --space-3: 10px; --outline-border: 5px solid red; }
CSS

scenario="a size on a bar button pads it past the bar's button reset"
cat >"$dir/init.js" <<'EOF2'
import { w } from 'lunebar';
const on_click = () => {};
export default { bars: { main: { left: [w.button(w.label(''), { size: 'lg', on_click })] } } };
EOF2
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 60 60
ok

scenario="an outline variant with no tone set borders a bar button with the accent"
cat >"$dir/init.js" <<'EOF2'
import { w } from 'lunebar';
const on_click = () => {};
export default { bars: { main: { left: [w.button(w.label(''), { variant: 'outline', on_click })] } } };
EOF2
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 50 50
ok

# The theme variables (#270), measured the same way.
scenario="--bar-density scales the space steps on the bar"
cat >"$dir/init.js" <<'EOF2'
import { w } from 'lunebar';
const on_click = () => {};
export default { bars: { main: { left: [w.button(w.label(''), { size: 'lg', on_click })] } } };
EOF2
cat >"$dir/style.css" <<'CSS'
window.bar > box { padding: 0; border: none; }
window.bar label { min-height: 40px; }
:root { --space: 8px; --bar-density: 0.5; }
CSS
# lg pads by --space-3: 1.5 × 8px × 0.5 = 6px a side.
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 52 52
ok

# A surface is a context root that re-derives the space steps: on the bar it must keep the bar's
# density, not go back to the global one (64).
scenario="a surface on the bar keeps --bar-density"
cat >"$dir/init.js" <<'EOF2'
import { w } from 'lunebar';
export default {
    bars: {
        main: {
            left: [w.button(w.label(''), { size: 'lg', surface: 'sunken', on_click: () => {} })],
        },
    },
};
EOF2
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 52 52
ok

scenario="--bar-height and --shadow-room size the bar"
echo "export default { bars: { main: {} } };" >"$dir/init.js"
cat >"$dir/style.css" <<'CSS'
:root { --bar-height: 30px; --shadow-room: 5px; --bar-padding-y: 0; --bar-edge-border: none; }
CSS
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 40 40
ok

# The shape a surface reads, --_shape-radius, stands in for a length here: unset, it falls back;
# a bottom bar takes --shape-radius-bottom-bar, a top bar --shape-radius.
cat >"$dir/style.css" <<'CSS'
:root { --shape-radius: 30px; --shape-radius-bottom-bar: 50px; }
window.bar > box { min-height: var(--_shape-radius, 20px); padding: 0; border: none; }
CSS

scenario="a top bar reads --shape-radius"
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 30 30
ok

scenario="a bottom bar reads --shape-radius-bottom-bar"
cat >"$dir/init.js" <<'EOF2'
export default { bars: { main: { position: 'bottom' } } };
EOF2
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 0 50
ok

scenario="with no shape set, a surface falls back to its own radius"
echo 'window.bar > box { min-height: var(--_shape-radius, 20px); padding: 0; border: none; }' >"$dir/style.css"
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$out" 0 20
ok

scenario="a style.css broken at startup sends a desktop notification"
echo "export default { bars: { main: {} } };" >"$dir/init.js"
printf 'window.bar > box { colr: red; }\n' >"$dir/style.css"
XDG_CONFIG_HOME=$config start "$lunebar"
logged "can't show a notification"
alive
echo "ok: $scenario"

scenario="notify_errors: false in init.js holds it back from the start"
echo "export default { notify_errors: false, bars: { main: {} } };" >"$dir/init.js"
XDG_CONFIG_HOME=$config start "$lunebar"
logged "running .*init.js"
sleep 1
if grep -q "can't show a notification" "$log"; then fail "notified ($scenario)"; fi
alive
echo "ok: $scenario"
