#!/bin/sh
#
# PROJECT:     LiberNT NTFS library tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Create children in a directory whose long name fills its base record
# COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
#
set -eu

frontend=$1

workdir=$(mktemp -d "${TMPDIR:-/tmp}/ntfslib-long-name-first-promotion.XXXXXX")
trap 'rm -r -- "$workdir"' EXIT HUP INT TERM
image="$workdir/test.ntfs"
long_x=$(printf '%0255d' 0)
long_y=$(printf '%0255d' 1)

"$frontend" --format "$image" 131072 0 8 LPTEST >/dev/null
"$frontend" --short-names --create-dir "$image" "/$long_x" >/dev/null
if ! "$frontend" --short-names --create-dir "$image" "/$long_x/small" >/dev/null; then
    echo "creating a small child in the 255-character directory failed" >&2
    exit 1
fi
if ! "$frontend" --short-names --create-dir "$image" "/$long_x/$long_y" >/dev/null; then
    echo "creating a 255-character child in the 255-character directory failed" >&2
    exit 1
fi

listed=$("$frontend" --list "$image" "/$long_x" | wc -l)
if test "$listed" -ne 2; then
    echo "listed $listed of 2 entries" >&2
    exit 1
fi
long_ea=$(printf '%0255d' 2)
head -c 600 /dev/zero | tr '\0' e > "$workdir/ea"
"$frontend" --create-dir "$image" "/$long_ea" >/dev/null
if ! "$frontend" --set-ea "$image" "/$long_ea" 0 USER.BIG "$workdir/ea" >/dev/null; then
    echo "setting a non-resident EA on the 255-character directory failed" >&2
    exit 1
fi
if ! "$frontend" --create-file "$image" "/$long_ea/$(printf '%060d' 0)" >/dev/null; then
    echo "creating a child in the 255-character directory with an EA failed" >&2
    exit 1
fi
listed=$("$frontend" --list "$image" "/$long_ea" | wc -l)
if test "$listed" -ne 1; then
    echo "listed $listed of 1 entry" >&2
    exit 1
fi
summary=$("$frontend" --check "$image" | tail -n 1)
case "$summary" in
    *" errors=0") ;;
    *) echo "check: $summary" >&2; exit 1 ;;
esac
