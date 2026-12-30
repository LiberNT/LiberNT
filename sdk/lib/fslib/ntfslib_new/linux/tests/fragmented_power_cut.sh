#!/bin/sh
#
# PROJECT:     LiberNT NTFS tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Runs one group of the power cut test on a fresh volume
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
#
set -eu

format=$1
test=$2
group=$3

workdir=$(mktemp -d "${TMPDIR:-/tmp}/ntfslib-powercut.XXXXXX")
trap 'rm -rf "$workdir"' EXIT HUP INT TERM
"$format" "$workdir/formatted" 16 4096 >/dev/null
"$test" "$workdir/formatted" "$workdir" "$group"
