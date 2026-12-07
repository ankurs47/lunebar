# Contributing

Design decisions live in [docs/design/](docs/design/README.md); code, architecture, testing and
doc-update rules are in [AGENTS.md](AGENTS.md). Read the relevant design section and `AGENTS.md`
before starting on anything sizeable.

## Workflow

1. Set up once as described in the [README](README.md#development), including `pre-commit install`.
2. Pick or open an issue and work on a branch (the pre-push hook blocks pushes to `main`).
3. Follow the rules and local checks in [AGENTS.md](AGENTS.md).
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

## Milestones

Milestones match the phases in [docs/design/plan.md](docs/design/plan.md#implementation-plan). Put an issue in
the phase that needs it, not the one where it would be nice to have.

## Licence

Contributions are MIT-licensed, like the rest of the project. MIT code may be reused with
attribution, and LGPL libraries (Astal, GNOME's) may be linked; GPL code such as Ashell is read
only, never copied.
