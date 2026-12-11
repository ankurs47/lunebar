#!/bin/bash
# Updates the screenshot tests' references (tests/smoke/screenshots/*.png) from CI's captures:
#   tools/ci/screenshots.sh [<run id>]
# Takes the `screenshots` artifact of the run given, else of the current branch's latest CI run;
# a failed smoke job keeps one. Look at the images before committing them.
set -euo pipefail
root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
cases=$root/tests/smoke/screenshots

run=${1:-$(gh run list --workflow ci.yml --branch "$(git -C "$root" branch --show-current)" \
    --limit 1 --json databaseId --jq '.[0].databaseId')}
[ -n "$run" ] || { echo "no CI run for this branch"; exit 1; }

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
gh run download "$run" --name screenshots --dir "$tmp"
for shot in "$tmp"/*.png; do
    case $shot in *.mask.png) continue ;; esac
    cp "$shot" "$cases/"
    echo "updated tests/smoke/screenshots/$(basename "$shot")"
done
