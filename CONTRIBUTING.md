# Contributing

Design decisions live in [docs/design/](docs/design/README.md); read the relevant section before
starting on anything sizeable.

## Workflow

1. Install the build dependencies (README, [Building](README.md#building)), then `pre-commit
   install` once per clone.
2. Pick or open an issue and work on a branch; `main` only changes through pull requests.
3. If a change alters a design decision, update the relevant file in `docs/design/` in the same PR.
4. Push the branch and open a pull request with `gh pr create`. Fill in the template and include
   `Closes #N` for the issue it finishes.
5. `CI ok` ([ci.yml](.github/workflows/ci.yml)) must pass before merging.

## Labels

Every issue gets one `type:*` label and usually one `area:*` label. Add a `compositor:*` label only
when the work is specific to one compositor:

- `type:*` (`feature`, `brainstorm`, `spike`, `infra`, `test`, `docs`) or `bug`
- `area:*` (`core`, `api`, `widgets`, `dropdowns`, `services`, `compositor`, `theming`, `tray`, `ci`, `perf`, `dev-env`, `repo`, `packaging`)
- `compositor:*` (`hyprland`, `niri`, `sway`, `generic`)

Run `gh label list` for descriptions.

## Releases

A merged version bump is a release: the PR raises `version` in `hosts/rust/Cargo.toml`, `Cargo.lock` and
`packaging/lunebar.spec`, and the [release workflow](.github/workflows/release.yml) then tags it,
publishes the notes and starts the Copr build. Release notes are generated from PR titles, grouped
by label; add `no-notes` to a PR that users need not read about. Details in
[docs/design/releasing.md](docs/design/releasing.md).

## License

Contributions are MIT-licensed, like the rest of the project. MIT code may be reused with
attribution, and LGPL libraries (Astal, GNOME's) may be linked; GPL code such as Ashell is read
only, never copied.
