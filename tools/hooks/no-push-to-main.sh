#!/bin/bash
# pre-push guard: main changes only through pull requests. GitHub's branch protection enforces
# this for everyone, admins included; the hook just fails fast, before the network round trip.
if [ "${PRE_COMMIT_REMOTE_BRANCH:-}" = "refs/heads/main" ]; then
  echo "Refusing to push to main. Push a branch and open a PR: gh pr create" >&2
  exit 1
fi
