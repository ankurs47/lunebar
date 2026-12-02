#!/bin/bash
# Lint Lua with lua-language-server's CLI check, using the repo's .luarc.json (same rules as the editor).
# Fedora: sudo dnf install lua-language-server   (Terra repo)
set -euo pipefail
# Terra's package installs no wrapper on PATH; run its binary with its main.lua directly.
if command -v lua-language-server >/dev/null; then
  luals=(lua-language-server)
elif [ -x /usr/libexec/lua-language-server/lua-language-server ]; then
  luals=(/usr/libexec/lua-language-server/lua-language-server /usr/share/lua-language-server/main.lua)
else
  echo "lua-language-server not found. Install it: sudo dnf install lua-language-server" >&2
  exit 1
fi
root=$(git rev-parse --show-toplevel)
log=$(mktemp -d)
trap 'rm -rf "$log"' EXIT
out=$("${luals[@]}" --check="$root" --configpath="$root/.luarc.json" \
  --checklevel=Warning --logpath="$log" \
  --metapath="${XDG_CACHE_HOME:-$HOME/.cache}/lunebar/luals-meta" 2>&1) || true
if [ -s "$log/check.json" ] && [ "$(jq 'length' "$log/check.json")" -gt 0 ]; then
  jq -r 'to_entries[] | .key as $f | .value[] |
    "\($f | sub("^file://"; "")):\(.range.start.line + 1): \(.code // "") \(.message)"' "$log/check.json" >&2
  exit 1
fi
if ! grep -qi 'no problems found' <<<"$out"; then
  echo "$out" >&2
  exit 1
fi
