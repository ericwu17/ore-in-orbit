#!/usr/bin/env bash
# Delete all local git branches whose names start with "claude/".
#
# Usage: tools/delete-claude-branches.sh [-n|--dry-run] [-y|--yes] [--remote]
#   -n, --dry-run  List the branches that would be deleted, delete nothing.
#   -y, --yes      Do not ask for confirmation.
#   --remote       Also delete the matching branches on origin.
#
# The currently checked-out branch is never deleted.

set -euo pipefail

dry_run=0
assume_yes=0
remote=0

for arg in "$@"; do
    case "$arg" in
        -n|--dry-run) dry_run=1 ;;
        -y|--yes) assume_yes=1 ;;
        --remote) remote=1 ;;
        -h|--help)
            sed -n '2,9p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            echo "Unknown option: $arg" >&2
            exit 1
            ;;
    esac
done

if ! git rev-parse --git-dir >/dev/null 2>&1; then
    echo "Not inside a git repository." >&2
    exit 1
fi

current=$(git symbolic-ref --quiet --short HEAD || true)

branches=()
while IFS= read -r b; do
    [ -z "$b" ] && continue
    if [ "$b" = "$current" ]; then
        echo "Skipping current branch: $b"
        continue
    fi
    branches+=("$b")
done < <(git for-each-ref --format='%(refname:short)' 'refs/heads/claude/')

remote_branches=()
if [ "$remote" -eq 1 ]; then
    git fetch --prune origin
    while IFS= read -r b; do
        [ -z "$b" ] && continue
        remote_branches+=("${b#origin/}")
    done < <(git for-each-ref --format='%(refname:short)' 'refs/remotes/origin/claude/')
fi

if [ "${#branches[@]}" -eq 0 ] && [ "${#remote_branches[@]}" -eq 0 ]; then
    echo "No claude/ branches to delete."
    exit 0
fi

if [ "${#branches[@]}" -gt 0 ]; then
    echo "Local branches to delete (${#branches[@]}):"
    printf '  %s\n' "${branches[@]}"
fi
if [ "${#remote_branches[@]}" -gt 0 ]; then
    echo "Branches to delete on origin (${#remote_branches[@]}):"
    printf '  %s\n' "${remote_branches[@]}"
fi

if [ "$dry_run" -eq 1 ]; then
    echo "Dry run: nothing deleted."
    exit 0
fi

if [ "$assume_yes" -ne 1 ]; then
    read -r -p "Delete these branches? [y/N] " reply
    case "$reply" in
        y|Y|yes|YES) ;;
        *) echo "Aborted."; exit 1 ;;
    esac
fi

if [ "${#branches[@]}" -gt 0 ]; then
    git branch -D "${branches[@]}"
fi
if [ "${#remote_branches[@]}" -gt 0 ]; then
    git push origin --delete "${remote_branches[@]}"
fi
