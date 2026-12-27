#!/bin/sh
#
# PROJECT:     LiberNT NTFS tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Verify that a failed deep directory-index split preserves the existing namespace
# COPYRIGHT:   Copyright 2026 LiberNT
#
set -eu
fuse_binary=$1
test_binary=$2
mkntfs_binary=$3
work=$(mktemp -d "${TMPDIR:-/tmp}/ntfslib-split-compensation.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

run_one() {
    mode=$1
    ordinal=$2
    image="$work/volume-$mode-$ordinal"
    truncate -s 32M "$image"
    "$mkntfs_binary" -FQ -c 4096 "$image" >/dev/null 2>&1
    "$test_binary" "$image" "$mode" "$ordinal"
    "$fuse_binary" --check "$image" | grep -q ' errors=0$'
}

run_one control 5
run_one inject 3
run_one inject 4
run_one inject 5
run_one inject 6
run_one inject 7
run_one alloc 5
run_one alloc 7
