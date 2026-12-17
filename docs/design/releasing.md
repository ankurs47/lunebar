# Releasing

How a version reaches users: tags, release notes and packages.

## Decisions

- **Trunk-based: releases are tagged on `main`;** there are no long-lived release branches. A
  `release/X.Y` branch is cut from a tag only when an old release needs a patch.
- **A version bump is the release.** A pull request ("Release vX.Y.Z") raises `version` in
  `Cargo.toml` (and `Cargo.lock`) and `Version` in `packaging/lunebar.spec`. When it merges, the
  `release` workflow tags that commit `vX.Y.Z` and publishes the release. A merge that leaves the
  version alone releases nothing.
- **One workflow does all of it.** A tag pushed with the default `GITHUB_TOKEN` starts no other
  workflow, so tagging, the GitHub release and the Copr build are jobs of the one `release` run,
  not separate on-tag workflows.
- **Versions are SemVer.** `-rc.N` (any `-` suffix) makes a GitHub pre-release. Before 1.0 a minor
  bump may break the API, as `docs/api.md` says.
- **The versions must agree.** `tools/ci/release-version.sh` fails when `Cargo.toml` and the spec
  differ or the version is not SemVer; CI runs it on every pull request, so a bad bump cannot merge.
- **Release notes are generated from pull requests,** grouped by label (`.github/release.yml`):
  `type:feature` and `bug` get their own groups, `type:docs`, `type:infra` and `type:test` are
  collected under maintenance, and a `no-notes` label leaves a pull request out. Squash merges mean
  one pull request title is one line, so titles are written for users. The release is published
  with the generated notes; a short summary can be added afterwards with `gh release edit`.
- **Copr builds releases only.** The workflow starts the build with `copr-cli buildscm` at the tag;
  there is no GitHub webhook, so a push to `main` builds nothing. The package version is the spec's
  `Version`, so every release is a new, higher RPM version. A packaging-only fix to an existing
  version raises the spec's `Release`.
- **Distro packages beyond Fedora** (#146) are further jobs of the same workflow, attached to the
  release.

## Cutting a release

1. Open a pull request that bumps the version in `Cargo.toml`, `Cargo.lock` and the spec. Nothing
   else changes in it.
2. Merge it once CI is green.
3. The `release` workflow tags, publishes the release with its notes and starts the Copr build.
   Look over the generated notes on the release page and edit them if they need a summary.

## Setup

The Copr build needs the repository secret `COPR_CONFIG`: the contents of `~/.config/copr`, which
holds an API token. Copr tokens expire after 180 days; when the workflow's Copr job fails with an
authentication error, renew the token on the Copr API page and update the secret.
