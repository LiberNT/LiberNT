#!/bin/sh
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Stands in for ext4_core: the first stress run reports a cut, the next one exits POWERCUT_STRESS_STATUS
# COPYRIGHT:   Copyright 2026 LiberNT
[ "$2" = stress ] || exit 0
if [ -e standin.cut ]; then
    echo "stand-in stress verification failed"
    exit "$POWERCUT_STRESS_STATUS"
fi
: > standin.cut
exit 77
