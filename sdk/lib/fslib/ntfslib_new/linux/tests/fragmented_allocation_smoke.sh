#!/bin/sh
#
# PROJECT:     LiberNT NTFS library tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Promote a fresh stream whose fragmented mapping needs extension records
# COPYRIGHT:   Copyright 2026 LiberNT contributors
#
set -eu

driver=$1
mkntfs=$2

workdir=$(mktemp -d "${TMPDIR:-/tmp}/ntfslib-fragalloc.XXXXXX")
trap 'rm -rf -- "$workdir"' EXIT HUP INT TERM
image="$workdir/fragmented.ntfs"
fill="$workdir/fill.bin"
list="$workdir/files.txt"

# Delete every other 64 KiB filler. A large allocation then consists of
# 16-cluster holes: 22 MiB needs about 352 runs, beyond both the old
# allocation cap and the mapping-pair capacity of one 1 KiB file record.
truncate -s 64M "$image"
"$mkntfs" -F -q -s 512 -c 4096 -L FRAGALLOC "$image" >/dev/null 2>&1
dd if=/dev/zero bs=65536 count=1 status=none | tr '\000' F >"$fill"

count=832
: >"$list"
i=0
while test "$i" -lt "$count"; do
    printf '/f%04d.bin=%s\n' "$i" "$fill" >>"$list"
    i=$((i + 1))
done
"$driver" --addfiles "$image" "$list" >/dev/null

i=0
while test "$i" -lt "$count"; do
    "$driver" --remove "$image" "/f$(printf '%04d' "$i").bin" >/dev/null
    i=$((i + 2))
done

"$driver" --create-file "$image" /large.bin >/dev/null
"$driver" --allocate "$image" /large.bin 23068672 >/dev/null

extents=$("$driver" --retrieval-pointers "$image" /large.bin 0 | grep -c .)
if test "$extents" -lt 342; then
    echo "expected a fragmented mapping, got $extents extents" >&2
    exit 1
fi

summary=$("$driver" --check "$image" | tail -n 1)
case "$summary" in
    *" errors=0") ;;
    *) echo "check: $summary" >&2; exit 1 ;;
esac
