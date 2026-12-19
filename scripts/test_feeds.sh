#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Ahmed ARIF <arif.ing@outlook.com>
#
# Offline test of scripts/feeds: local repositories stand in for the feed
# servers, so it needs git and nothing from the network.

set -u

SOURCE_DIR=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd -P)
WORK=$(mktemp -d "${TMPDIR:-/tmp}/feeds-test.XXXXXX") || exit 1
trap 'rm -rf "$WORK"' EXIT

FAILURES=0
CHECKS=0

check() {
	CHECKS=$((CHECKS + 1))
	if [ "$2" = "$3" ]; then
		echo "ok: $1"
	else
		echo "FAIL: $1: got '$2', expected '$3'"
		FAILURES=$((FAILURES + 1))
	fi
}

commit() {
	echo "$2" > "$1/file"
	git -C "$1" add file
	git -C "$1" -c user.name=test -c user.email=test@invalid commit --quiet -m "$2"
	git -C "$1" rev-parse HEAD
}

head_of() {
	git -C "$TREE/submodules/$1" rev-parse HEAD 2>/dev/null || echo none
}

feeds() {
	sh "$TREE/scripts/feeds" "$@" >"$WORK/out" 2>&1
}

TREE="$WORK/tree"
mkdir -p "$TREE/scripts" "$WORK/branchfeed" "$WORK/pinnedfeed"
cp "$SOURCE_DIR/scripts/feeds" "$TREE/scripts/feeds"
git init --quiet -b main "$WORK/branchfeed"
git init --quiet -b main "$WORK/pinnedfeed"
BRANCH_FIRST=$(commit "$WORK/branchfeed" one)
PINNED=$(commit "$WORK/pinnedfeed" pinned)
PINNED_TIP=$(commit "$WORK/pinnedfeed" later)

cat > "$TREE/feeds.conf.default" <<CONF
src-git branchfeed file://$WORK/branchfeed;main
src-git-explicit pinnedfeed file://$WORK/pinnedfeed;$PINNED
CONF

feeds update
check "default update succeeds" "$?" 0
check "default update clones a src-git feed" "$(head_of branchfeed)" "$BRANCH_FIRST"
check "default update leaves a src-git-explicit feed out" "$(head_of pinnedfeed)" none

feeds update pinnedfeed
check "explicit update succeeds" "$?" 0
check "explicit update checks out the pinned commit" "$(head_of pinnedfeed)" "$PINNED"
check "the pinned commit is not the branch tip" "$([ "$PINNED" != "$PINNED_TIP" ] && echo yes)" yes

BRANCH_SECOND=$(commit "$WORK/branchfeed" two)
feeds update
check "update of populated feeds succeeds" "$?" 0
check "a populated src-git feed advances to its branch tip" "$(head_of branchfeed)" "$BRANCH_SECOND"
check "a populated src-git-explicit feed is left as it is" "$(head_of pinnedfeed)" "$PINNED"

feeds update branchfeed pinnedfeed
check "update of named populated feeds succeeds" "$?" 0
check "a populated pinned feed stays on its commit" "$(head_of pinnedfeed)" "$PINNED"

feeds list
check "list shows the src-git-explicit feed" "$(grep -c '^pinnedfeed ' "$WORK/out")" 1

feeds update missing
check "an unknown feed is refused" "$?" 1

echo "$CHECKS checks, $FAILURES failures"
[ "$FAILURES" -eq 0 ]
