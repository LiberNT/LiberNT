#!/bin/sh
#
# PROJECT:     LiberNT NTFS tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check on-disk allocation when changing compression fails
# COPYRIGHT:   Copyright 2026 LiberNT
#
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
truncate -s 32M "$work/base"
"$2" -FQ -c 4096 "$work/base" >/dev/null 2>&1
dd if=/dev/zero bs=65536 count=2 2>/dev/null | tr '\000' x > "$work/payload"
"$3" "$work/base" "$work/payload" /payload
tr x y < "$work/payload" > "$work/replacement"
for operation in compress decompress rewrite; do
    if [ "$operation" = decompress ]; then
        "$5" --set-compression "$work/base" /payload 1
    fi
    for recovery in recovered uncertain; do
        cp --sparse=always "$work/base" "$work/test"
        "$1" "$work/test" "$recovery" "$operation"
        "$4" "$work/test" /payload > "$work/reopened"
        expected=$work/payload
        if [ "$operation" = rewrite ] && [ "$recovery" = uncertain ]; then
            expected=$work/replacement
        fi
        cmp "$expected" "$work/reopened"
    done
    if [ "$operation" != rewrite ]; then
        for recovery in uncertain-written unreadable; do
            cp --sparse=always "$work/base" "$work/test"
            "$1" "$work/test" "$recovery" "$operation"
            "$4" "$work/test" /payload > "$work/reopened"
            cmp "$work/payload" "$work/reopened"
        done
    fi
done

separate=$work/separate-owner
truncate -s 32M "$separate"
"$2" -FQ -c 4096 "$separate" >/dev/null 2>&1
"$5" --create-file "$separate" /payload >/dev/null 2>&1
long=
i=0
while [ $i -lt 240 ]; do
    long=L$long
    i=$((i + 1))
done
"$5" --link "$separate" /payload "/$long" >/dev/null 2>&1
dd if=/dev/zero bs=4120 count=1 2>/dev/null | tr '\000' x > "$work/frame"
offset=0
i=0
while [ $i -lt 16 ]; do
    "$5" --write "$separate" /payload $offset "$work/frame" >/dev/null 2>&1
    offset=$((offset + 4120))
    i=$((i + 1))
done
dd if=/dev/zero bs=$((4120 * 16)) count=1 2>/dev/null | tr '\000' x > "$work/separate-payload"
cp --sparse=always "$separate" "$work/count"
counts=$("$1" "$work/count" count compress)
printf '%s\n' "$counts" | grep -q '^record 28 writes 1$'
printf '%s\n' "$counts" | grep -q '^record 27 writes 1$'
printf '%s\n' "$counts" | grep -q '^total-records 2$'
cp --sparse=always "$separate" "$work/separate-compressed"
"$5" --set-compression "$work/separate-compressed" /payload 1 >/dev/null 2>&1
for operation in compress decompress; do
    if [ "$operation" = compress ]; then
        matrix_base=$separate
    else
        matrix_base=$work/separate-compressed
    fi
    for target in 27 28; do
        for recovery in recovered uncertain uncertain-written unreadable; do
            cp --sparse=always "$matrix_base" "$work/test"
            "$1" "$work/test" "$recovery" "$operation" "$target"
            "$4" "$work/test" /payload > "$work/reopened"
            cmp "$work/separate-payload" "$work/reopened"
        done
    done
done
