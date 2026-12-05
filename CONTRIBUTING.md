# Contributing

Lunebar is in its design phase. Decisions live in the [design docs](docs/design/README.md) and are
summarised in [AGENTS.md](AGENTS.md); read both before starting on anything sizeable.

## Workflow

1. Set up once as described in the [README](README.md#development), including `pre-commit install`.
2. Pick or open an issue, then work on a branch. Nothing is pushed to `main`; the pre-push hook
   refuses it.
3. Push the branch and open a pull request with `gh pr create`. Fill in the template, and write
   `Closes #N` for the issue it finishes.
4. CI builds and tests with cargo (clippy warnings fail the build), runs the pre-commit hooks
   (rustfmt and tsc among them), and runs headless Sway smoke, leak and budget tests.
   `CI ok` must pass before merging.
5. If the change alters a decision, update the files in `docs/design/` and AGENTS.md in the same pull request.

## Labels

Every issue gets one `type:*` label and usually one `area:*` label. Add a `compositor:*` label only
when the work is specific to one compositor.

| Label | Use for |
|---|---|
| `type:feature` | Implementation work |
| `type:brainstorm` | A design question; the output is a decision in the design doc |
| `type:spike` | A time-boxed experiment that answers a question |
| `type:infra` | Repo, tooling, CI |
| `type:test` | Tests and test infrastructure |
| `type:docs` | Documentation |
| `bug` | Something that doesn't work as it should |
| `area:*` | The part of the code: `core`, `api`, `widgets`, `dropdowns`, `services`, `compositor`, `theming`, `tray`, `ci`, `perf`, `dev-env`, `repo`, `packaging` |
| `compositor:*` | `hyprland`, `niri`, `sway`, or `generic` (ext-workspace, foreign-toplevel) |

`gh label list` shows the full descriptions.

## Milestones

Milestones are the phases of the plan. An issue goes in the phase that needs it, not the one where it
would be nice to have.

| Milestone | Exit |
|---|---|
| Phase 0: Foundations | CI green on an empty project, `main` protected, every brainstorm decided |
| Phase 1: Core runtime | A JS-configured clock + workspaces bar runs on headless Sway in CI |
| Phase 2: Hyprland daily driver | Lunebar replaces the author's Quickshell bar on Hyprland |
| Phase 3: Niri | Daily-drivable on Niri |
| Phase 4: Sway | Modes and keyboard layout work on Sway |
| Phase 5: 1.0 | 1.0 released on COPR |

## Licence

Contributions are MIT-licensed, like the rest of the project. MIT code may be reused with
attribution, and LGPL libraries (Astal, GNOME's) may be linked; GPL code such as Ashell is read
only, never copied.
