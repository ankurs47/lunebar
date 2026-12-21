#!/bin/sh
# Writes types/lunebar.d.ts, what configs are type-checked against (config.md, "Editor support"):
# tsc's declarations of the JS layer from its JSDoc, bundled by rollup-plugin-dts into one file
# holding index.js's exports and the types they reach. The pre-commit hook runs it, so a stale
# file fails there and in CI. Needs tsc, rollup and rollup-plugin-dts (with
# @typescript/typescript6) installed together, as the hook does.
set -eu
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
tsc -p tools/types/tsconfig.json --outDir "$out"
mkdir -p "$out/lunebar/generated"
cp js/lunebar/generated/host_functions.d.ts "$out/lunebar/generated/"
cp js/lunebar/generated/service_types.d.ts "$out/lunebar/generated/"
rollup --silent -p dts -f es -i "$out/lunebar/index.d.ts" -o types/lunebar.d.ts
