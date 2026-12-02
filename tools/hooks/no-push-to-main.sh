#!/bin/bash
# pre-push guard: main changes only through pull requests. GitHub can't enforce this on a
# private repo on the Free plan, so this hook does it locally until the repo is public.
# Escape hatch for emergencies: LUNEBAR_ALLOW_MAIN_PUSH=1 git push ...
if [ "${PRE_COMMIT_REMOTE_BRANCH:-}" = "refs/heads/main" ] && [ "${LUNEBAR_ALLOW_MAIN_PUSH:-}" != 1 ]; then
  echo "Refusing to push to main. Push a branch and open a PR: gh pr create" >&2
  exit 1
fi
