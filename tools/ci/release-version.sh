#!/bin/bash
# Checks the release version and prints it:
#   tools/ci/release-version.sh [Cargo.toml [packaging/lunebar.spec]]
# It must be SemVer 2.0 (semver.org) without build metadata, which RPM and tags can't carry, and
# the spec must agree with Cargo.toml. RPM forbids "-" in Version, so a pre-release's "-" is "~"
# there: Cargo's 0.2.0-rc.1 is the spec's 0.2.0~rc.1, which also sorts before 0.2.0.
set -euo pipefail
root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
cargo=${1:-$root/Cargo.toml}
spec=${2:-$root/packaging/lunebar.spec}

# The grammar from semver.org, minus the build metadata.
number='(0|[1-9][0-9]*)'
identifier='(0|[1-9][0-9]*|[0-9]*[a-zA-Z-][0-9a-zA-Z-]*)'
semver="^$number\.$number\.$number(-$identifier(\.$identifier)*)?\$"

version=$(sed -n 's/^version = "\(.*\)"$/\1/p' "$cargo" | head -1)
spec_version=$(sed -n 's/^Version:[[:space:]]*//p' "$spec" | head -1)

[[ $version =~ $semver ]] || { echo "release-version: '$version' in $cargo is not SemVer (MAJOR.MINOR.PATCH[-pre])" >&2; exit 1; }
[ "${version/-/\~}" = "$spec_version" ] || {
    echo "release-version: $cargo says '$version' but $spec says '$spec_version'" >&2
    exit 1
}
echo "$version"
