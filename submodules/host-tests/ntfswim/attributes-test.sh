#!/bin/sh
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The policy of an image adds file attributes and keeps the times
# COPYRIGHT:   Copyright 2026 LiberNT
set -eu

ntfsimg=$1
work=$(mktemp -d "${TMPDIR:-/tmp}/ntfsattr.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
volume=$work/volume.ntfs

"$ntfsimg" --format "$volume" 32768 2048 8 LiberNT >/dev/null
"$ntfsimg" --create-dir "$volume" "/A folder" >/dev/null
"$ntfsimg" --create-file "$volume" "/A folder/desktop.ini" 0x20 >/dev/null
"$ntfsimg" --create-file "$volume" "/A folder/other.ini" 0x20 >/dev/null
before=$("$ntfsimg" --basic "$volume" "/A folder/desktop.ini")

cat >"$work/policy.txt" <<'POLICY'
dir /=O:SYG:SYD:PAI(A;OICI;FA;;;SY)
dirs /=O:SYG:SYD:PAI(A;OICI;FA;;;SY)
files /=O:SYG:SYD:(A;ID;FA;;;SY)
attributes A folder=1
attributes A folder/desktop.ini=6
POLICY
"$ntfsimg" --apply-security "$volume" "$work/policy.txt"

check() {
    found=$("$ntfsimg" --basic "$volume" "$1" | awk '{ print $NF }')
    test "$found" = "$2" || {
        echo "FAIL: $1 has the attributes $found, expected $2"
        exit 1
    }
}
check "/A folder" 0x00000011
check "/A folder/desktop.ini" 0x00000026
check "/A folder/other.ini" 0x00000020

after=$("$ntfsimg" --basic "$volume" "/A folder/desktop.ini")
test "$(echo "$after" | awk '{ print $1, $2 }')" = "$(echo "$before" | awk '{ print $1, $2 }')" || {
    echo "FAIL: the times changed from $before to $after"
    exit 1
}

echo "attributes A folder=x" >>"$work/policy.txt"
if "$ntfsimg" --apply-security "$volume" "$work/policy.txt" 2>/dev/null; then
    echo "FAIL: a policy with a wrong attribute was accepted"
    exit 1
fi
"$ntfsimg" --check "$volume" | grep -q 'errors=0'
echo "PASS: the policy adds the attributes"
