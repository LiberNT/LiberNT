#!/bin/sh
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Checks that powercut.sh fails with its no-cut status and diagnostic when the tool never reaches a cut
# COPYRIGHT:   Copyright 2026 LiberNT
# usage: powercut-nocut.sh POWERCUT
OUT="$("$1" true default 2>&1)"
STATUS=$?
printf '%s\n' "$OUT"
[ $STATUS -eq 77 ] && exit 77
[ $STATUS -eq 3 ] || { echo "powercut.sh exited $STATUS, not 3"; exit 1; }
printf '%s\n' "$OUT" | grep -qx "the run ended before the first cut" || { echo "the no-cut diagnostic is missing"; exit 1; }
exit 0
