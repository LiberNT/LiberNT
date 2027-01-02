#!/bin/sh
#
# PROJECT:     LiberNT NTFS tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A failed post-commit cluster release must not fail the committed operation
# COPYRIGHT:   Copyright 2026 LiberNT
#
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
for operation in truncate sparse-truncate zero-data compress decompress compressed-rewrite compressed-shrink delete-named-stream; do
    for mode in control inject; do
        truncate -s 32M "$work/volume"
        "$3" -FQ -c 4096 "$work/volume" >/dev/null 2>&1
        "$1" "$work/volume" "$operation" "$mode"
        if [ "$mode" = control ]; then
            "$2" --check "$work/volume" | grep -q ' errors=0$'
        else
            # A release fault after the commit may leak the released space and nothing more:
            # one lost-clusters error, which the repairing pass reclaims completely.
            "$2" --check "$work/volume" | grep -q ' errors=1$'
            "$2" --check "$work/volume" --fix | grep -q ' errors=0$'
            "$2" --check "$work/volume" | grep -q ' errors=0$'
        fi
    done
done
