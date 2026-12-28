#!/bin/sh
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Formats an image with mkfs.ext4, runs the dosattrib round-trip pinning test on it and checks the volume with e2fsck
# usage: dosattrib.sh TOOL
TOOL="$1"
PATH="$PATH:/usr/sbin:/sbin"
command -v mkfs.ext4 > /dev/null && command -v e2fsck > /dev/null || exit 77
DIR="$(mktemp -d)" || exit 2
trap 'rm -rf "$DIR"' EXIT
cd "$DIR" || exit 2
truncate -s 128M image && mkfs.ext4 -q -F image 2> /dev/null || exit 2
"$TOOL" image || exit 1
e2fsck -fn image > /dev/null 2>&1 && exit 0
echo "e2fsck rejected the volume after the attribute round-trips"
exit 1
