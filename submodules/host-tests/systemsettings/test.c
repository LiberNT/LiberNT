/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify Settings defers timer refreshes while a dropdown menu is open and flushes after close
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include "base/applications/systemsettings/refreshgate.h"

static int Failures;

static void
Check(int Condition, const char *Message)
{
    if (!Condition)
    {
        fprintf(stderr, "FAIL: %s\n", Message);
        Failures++;
    }
}

int main(void)
{
    int Deferred = 0;

    /* With no dropdown open, refresh runs immediately */
    Check(SettingsShouldRebuildNow(0, &Deferred) == 1, "refresh with menu closed should run immediately");
    Check(Deferred == 0, "deferred flag should remain clear when menu is closed");

    /* While timezone dropdown is open, 1-second timer refresh must defer instead of closing the menu */
    Check(SettingsShouldRebuildNow(1, &Deferred) == 0, "refresh with menu open must be deferred");
    Check(Deferred == 1, "deferred flag must be set while menu is open");

    /* Repeated timer ticks while menu stays open must keep deferring */
    Check(SettingsShouldRebuildNow(1, &Deferred) == 0, "second refresh with menu open must still defer");
    Check(SettingsTakeDeferredRefresh(1, &Deferred) == 0, "cannot flush deferred refresh while menu is still open");
    Check(Deferred == 1, "deferred flag must remain set until menu closes");

    /* Once menu closes, deferred refresh fires once and clears the flag */
    Check(SettingsTakeDeferredRefresh(0, &Deferred) == 1, "closing menu must trigger the deferred refresh");
    Check(Deferred == 0, "deferred flag must clear after taking it");
    Check(SettingsTakeDeferredRefresh(0, &Deferred) == 0, "no second refresh after deferred flag cleared");

    /* If a selection already triggered a rebuild, closing the menu must not rebuild again */
    Check(SettingsShouldRebuildNow(1, &Deferred) == 0, "defer refresh while menu open");
    Deferred = 0;
    Check(SettingsTakeDeferredRefresh(0, &Deferred) == 0, "cleared deferred flag must not trigger duplicate rebuild");

    return Failures ? 1 : 0;
}
