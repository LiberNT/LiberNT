#!/bin/sh
#
# PROJECT:     LiberNT NTFS library tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Promote a fresh stream whose fragmented mapping needs extension records
# COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
#
set -eu

driver=$1
mkntfs=$2
rollback_test=$3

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

printf seed >"$workdir/seed"
for initial in 0 4096; do
    for failure in --fragmented --fragmented-initial; do
        "$driver" --create-file "$image" /rollback.bin >/dev/null
        "$driver" --write "$image" /rollback.bin 0 "$workdir/seed" >/dev/null
        if test "$initial" -ne 0; then
            "$driver" --allocate "$image" /rollback.bin "$initial" >/dev/null
        fi
        "$rollback_test" "$failure" "$image"
        "$driver" --cat "$image" /rollback.bin | cmp - "$workdir/seed"
        "$driver" --streams "$image" /rollback.bin | grep -Fqx '::$DATA 4 23068672'
        "$driver" --check "$image" | grep -q ' errors=0$'
        "$driver" --remove "$image" /rollback.bin >/dev/null
    done
done

"$driver" --create-file "$image" /large.bin >/dev/null
printf side >"$workdir/side"
"$driver" --write "$image" /large.bin 0 "$workdir/seed" >/dev/null
"$driver" --write "$image" /large.bin:side 0 "$workdir/side" >/dev/null
"$driver" --allocate "$image" /large.bin 23068672 >/dev/null
"$driver" --cat "$image" /large.bin | cmp - "$workdir/seed"
"$driver" --cat "$image" /large.bin:side | cmp - "$workdir/side"
"$driver" --streams "$image" /large.bin | grep -Fqx '::$DATA 4 23068672'
"$driver" --streams "$image" /large.bin | grep -Fqx ':side:$DATA 4 0'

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
