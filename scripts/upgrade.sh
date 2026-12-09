#!/usr/bin/env bash
#
# PROJECT:     LiberNT Scripts
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Update this fork with the upstream LiberNT repository
# COPYRIGHT:   Copyright 2026 Prashanth
#
# Usage: scripts/upgrade.sh [--rebase] [--push] [--branch <name>] [--dry-run]
#   --rebase       Rebase local commits onto upstream instead of merging
#   --push         Push the updated branch to origin afterwards
#   --branch NAME  Branch to update (default: master)
#   --dry-run      Fetch and show what would change, without changing anything

set -euo pipefail

UPSTREAM_URL="${LIBERNT_UPSTREAM_URL:-https://github.com/LiberNT/LiberNT.git}"
UPSTREAM_REMOTE="upstream"
BRANCH="master"
MODE="merge"
PUSH=0
DRY_RUN=0

die() { echo "upgrade: $*" >&2; exit 1; }
info() { echo "==> $*"; }

while [ $# -gt 0 ]; do
    case "$1" in
        --rebase) MODE="rebase" ;;
        --push) PUSH=1 ;;
        --branch) shift; [ $# -gt 0 ] || die "--branch needs a value"; BRANCH="$1" ;;
        --dry-run) DRY_RUN=1 ;;
        -h|--help) sed -n '8,12p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown option: $1" ;;
    esac
    shift
done

cd "$(git -C "$(dirname "$0")" rev-parse --show-toplevel)" || die "not inside a git repository"

if ! git remote get-url "$UPSTREAM_REMOTE" >/dev/null 2>&1; then
    info "Adding remote '$UPSTREAM_REMOTE' -> $UPSTREAM_URL"
    [ "$DRY_RUN" -eq 1 ] || git remote add "$UPSTREAM_REMOTE" "$UPSTREAM_URL"
fi

if [ "$DRY_RUN" -eq 1 ] && ! git remote get-url "$UPSTREAM_REMOTE" >/dev/null 2>&1; then
    FETCH_SRC="$UPSTREAM_URL"
    git fetch --no-tags "$FETCH_SRC" "$BRANCH"
    UPSTREAM_REF="FETCH_HEAD"
else
    info "Fetching $UPSTREAM_REMOTE"
    git fetch --prune "$UPSTREAM_REMOTE"
    UPSTREAM_REF="$UPSTREAM_REMOTE/$BRANCH"
fi

git rev-parse --verify --quiet "$UPSTREAM_REF" >/dev/null || die "upstream has no branch '$BRANCH'"
git rev-parse --verify --quiet "refs/heads/$BRANCH" >/dev/null || die "no local branch '$BRANCH'"

BEHIND=$(git rev-list --count "$BRANCH..$UPSTREAM_REF")
AHEAD=$(git rev-list --count "$UPSTREAM_REF..$BRANCH")
info "$BRANCH is $BEHIND commit(s) behind and $AHEAD commit(s) ahead of upstream"

if [ "$BEHIND" -eq 0 ]; then
    info "Already up to date"
    if [ "$PUSH" -eq 0 ] || [ "$DRY_RUN" -eq 1 ] || \
       [ "$(git rev-parse "$BRANCH")" = "$(git rev-parse --verify --quiet "origin/$BRANCH" || true)" ]; then
        exit 0
    fi
    git() { command git -c credential.helper= -c 'credential.helper=!gh auth git-credential' "$@"; }
    command -v gh >/dev/null 2>&1 && gh auth status >/dev/null 2>&1 || unset -f git
    info "Pushing $BRANCH to origin"
    git push origin "$BRANCH"
    exit 0
fi

if [ "$DRY_RUN" -eq 1 ]; then
    info "Incoming commits:"
    git log --oneline --no-decorate "$BRANCH..$UPSTREAM_REF" | head -50
    [ "$BEHIND" -le 50 ] || echo "... and $((BEHIND - 50)) more"
    exit 0
fi

[ -z "$(git status --porcelain --untracked-files=no)" ] || die "working tree has uncommitted changes; commit or stash them first"
git rev-parse -q --verify MERGE_HEAD >/dev/null && die "a merge is already in progress"
[ -d "$(git rev-parse --git-path rebase-merge)" ] || [ -d "$(git rev-parse --git-path rebase-apply)" ] && die "a rebase is already in progress"

START_BRANCH=$(git symbolic-ref --quiet --short HEAD || true)
if [ "$START_BRANCH" != "$BRANCH" ]; then
    info "Switching to $BRANCH"
    git switch "$BRANCH"
fi

BACKUP="refs/upgrade-backup/$BRANCH"
git update-ref "$BACKUP" "$BRANCH"
info "Saved previous $BRANCH as $BACKUP"

if [ "$AHEAD" -eq 0 ]; then
    info "Fast-forwarding $BRANCH"
    git merge --ff-only "$UPSTREAM_REF"
elif [ "$MODE" = "rebase" ]; then
    info "Rebasing $AHEAD local commit(s) onto upstream"
    git rebase "$UPSTREAM_REF" || die "rebase stopped on a conflict; resolve it and run 'git rebase --continue', or 'git rebase --abort'"
else
    info "Merging upstream into $BRANCH"
    git merge --no-edit "$UPSTREAM_REF" || die "merge stopped on a conflict; resolve it and commit, or run 'git merge --abort'"
fi

git submodule update --init --recursive >/dev/null 2>&1 || true

if [ "$PUSH" -eq 1 ]; then
    if command -v gh >/dev/null 2>&1 && gh auth status >/dev/null 2>&1; then
        git() { command git -c credential.helper= -c 'credential.helper=!gh auth git-credential' "$@"; }
    fi
    if [ "$MODE" = "rebase" ] && [ "$AHEAD" -gt 0 ]; then
        info "Pushing rebased $BRANCH to origin (with lease)"
        git push --force-with-lease origin "$BRANCH"
    else
        info "Pushing $BRANCH to origin"
        git push origin "$BRANCH"
    fi
fi

info "Done: $(git log -1 --oneline --no-decorate "$BRANCH")"
info "Undo with: git reset --hard $BACKUP"
