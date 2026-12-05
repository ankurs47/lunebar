#!/bin/bash
# Opens an issue when a vendored JS library has a newer release on npm; run weekly by
# .github/workflows/vendor.yml. An open update issue is retitled to the latest version instead.
# Needs curl, jq and gh (logged in, or GH_TOKEN). usage: tools/ci/vendor-check.sh
set -euo pipefail
cd "$(dirname "$0")/../.."

name=alien-signals
dir=js/lunebar/vendor/alien-signals

vendored=$(sed -n "s|^// $name \([0-9][0-9.]*\),.*|\1|p" "$dir/index.mjs")
[ -n "$vendored" ] || { echo "no '// $name <version>,' header in $dir/index.mjs" >&2; exit 1; }
latest=$(curl -fsS "https://registry.npmjs.org/$name/latest" | jq -r .version)
echo "$name: vendored $vendored, latest $latest"
[ "$vendored" = "$latest" ] && exit 0

prefix="Update vendored $name"
title="$prefix to $latest"
open=$(gh issue list --state open --limit 200 --json number,title \
    --jq "map(select(.title | startswith(\"$prefix\"))) | .[0].number // empty")
if [ -n "$open" ]; then
    gh issue edit "$open" --title "$title"
    exit 0
fi

gh issue create --label area:core --title "$title" --body "$(cat <<EOF
$name $latest is out; \`$dir/\` has $vendored. Changes: https://github.com/stackblitz/alien-signals/releases

- [ ] Copy \`esm/index.mjs\` and \`esm/system.mjs\` from \`npm pack $name@$latest\` over the vendored files, keeping each file's licence header with the new version number.
- [ ] Update the version in the dependency table in \`docs/design/architecture.md\`.
- [ ] Check the release notes against what Lunebar's layer relies on (\`signal.js\`, \`effect.js\`, \`flush.js\`, \`source.js\`): \`startBatch\`/\`endBatch\` and the flush running everything queued during it; child effects disposed when their parent re-runs or stops, and a computed's when it loses its last subscriber; \`getActiveSub\`/\`setActiveSub\`; a computed or effect read with no active subscriber linking nothing.
- [ ] Copy \`types/index.d.ts\` and \`types/system.d.ts\` over \`index.d.mts\` and \`system.d.ts\` the same way, for tsc.
- [ ] \`cargo test\` (and \`tools/bench/run.sh cargo test --test js\` for the widget tests); compare \`tools/bench/signals.js\` before and after.
EOF
)"
