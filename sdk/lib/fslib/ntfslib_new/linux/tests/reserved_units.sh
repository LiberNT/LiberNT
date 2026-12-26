#!/bin/sh
#
# PROJECT:     LiberNT NTFS tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Run the reserved units test on a fresh volume
# COPYRIGHT:   Copyright 2026 LiberNT
#
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"$1" "$work/formatted" 16 4096 >/dev/null 2>&1
"$2" "$work/formatted" "$work"
