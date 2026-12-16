#!/bin/sh
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Checks that powercut.sh fails when a stress run after a cut fails instead of reaching a cut or its end
# COPYRIGHT:   Copyright 2026 LiberNT
# usage: powercut-stressfail.sh POWERCUT STANDIN
FAILED=0
for EXPECTED in 1 2 127; do
    OUT="$(POWERCUT_STRESS_STATUS=$EXPECTED "$1" "$2" default 2>&1)"
    STATUS=$?
    printf '%s\n' "$OUT"
    [ $STATUS -eq 77 ] && exit 77
    [ $STATUS -eq 4 ] || { echo "stress status $EXPECTED: powercut.sh exited $STATUS, not 4"; FAILED=1; continue; }
    printf '%s\n' "$OUT" | grep -qx "the stress run for cut at write 150 exited $EXPECTED" ||
        { echo "stress status $EXPECTED: the failure diagnostic is missing"; FAILED=1; }
    printf '%s\n' "$OUT" | grep -qx "stand-in stress verification failed" ||
        { echo "stress status $EXPECTED: the stress output is missing"; FAILED=1; }
done
exit $FAILED
