#!/bin/sh
# Regenerates docs/reference.html from the JSDoc on the public exports (docs/design/api.md).
# Needs typedoc (with typescript 5.x) on PATH, as the pre-commit hook installs; run from anywhere.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
tsc_json="$tmp/tsconfig.json"
cat >"$tsc_json" <<JSON
{"extends":"$PWD/tsconfig.json","compilerOptions":{"noEmit":true},
 "include":["$PWD/js/lunebar/index.js","$PWD/types/globals.d.ts"],"exclude":["$PWD/js/lunebar/vendor"]}
JSON
typedoc --logLevel Error --json "$tmp/api.json" \
  --tsconfig "$tsc_json" --entryPoints js/lunebar/index.js --skipErrorChecking --name lunebar
[ -f docs/reference.html ] || sed 's/<title>.*<\/title>/<title>API reference — Lunebar<\/title>/' docs/api.html >docs/reference.html
# The sidebar and search index are brought up to date even when an export lacks a description,
# which fails the run after the page is whole.
status=0
python3 tools/docs/reference.py "$tmp/api.json" docs/reference.html || status=$?
python3 tools/docs/toc.py
exit "$status"
