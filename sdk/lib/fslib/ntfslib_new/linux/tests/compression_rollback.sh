#!/bin/sh
#
# PROJECT:     LiberNT NTFS tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check on-disk allocation when changing compression fails
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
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
done
