#!/bin/bash
# Checks the release version and prints it:
#   tools/ci/release-version.sh [hosts/rust/Cargo.toml [packaging/lunebar.spec [Cargo.lock]]]
# It must be SemVer 2.0 (semver.org) with two limits: no build metadata, and no "-" inside a
# pre-release identifier, because RPM and tags can't carry them (and "alpha-1" would collide with
# "alpha.1" once RPM maps both to a "~" version). Cargo.toml, the spec and Cargo.lock must agree
# (cargo vendor --locked fails on a stale lock). RPM forbids "-" in Version, so a pre-release's
# "-" is "~" there: Cargo's 0.2.0-rc.1 is the spec's 0.2.0~rc.1, which also sorts before 0.2.0.
set -euo pipefail

if [ $# -lt 3 ]; then
    root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
fi
cargo=${1:-$root/hosts/rust/Cargo.toml}
spec=${2:-$root/packaging/lunebar.spec}
lock=${3:-$root/Cargo.lock}

number='(0|[1-9][0-9]*)'
identifier='(0|[1-9][0-9]*|[0-9]*[a-zA-Z][0-9a-zA-Z]*)'
semver="^$number\.$number\.$number(-$identifier(\.$identifier)*)?\$"

# sed quits at the first match, so a second one can't break a pipe.
version=$(sed -n 's/^version = "\(.*\)"$/\1/;t found;d;:found;p;q' "$cargo")
spec_version=$(sed -n 's/^Version:[[:space:]]*//;t found;d;:found;p;q' "$spec")
lock_version=$(awk '$0 == "name = \"lunebar\"" { getline; if ($1 == "version") { gsub(/"/, "", $3); print $3; exit } }' "$lock")

fail() {
    echo "release-version: $1" >&2
    exit 1
}

[[ $version =~ $semver ]] || fail "'$version' in $cargo is not SemVer (MAJOR.MINOR.PATCH[-pre], no hyphens in identifiers)"
[ "${version/-/\~}" = "$spec_version" ] || fail "$cargo says '$version' but $spec says '$spec_version'"
[ "$version" = "$lock_version" ] || fail "$cargo says '$version' but $lock says '$lock_version'; run cargo update -p lunebar"
echo "$version"
