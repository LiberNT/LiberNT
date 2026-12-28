/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A rundown that was waited for stays closed, can be waited for again, and opens only when it is initialized anew
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ex/exrundown.c"
#include <hostrt.h>

static EX_RUNDOWN_REF Rundown;
static ULONG Held, Waits;

/* The waiter sleeps: the holders let go one after the other, and only the last one may wake it */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Reason == WrRundown && Mode == KernelMode && !Alertable && Timeout == NULL);
    Waits++;
    while (Held != 0)
    {
        HOST_CHECK(!KeReadStateEvent(Object));
        HOST_CHECK_MSG(!ExfAcquireRundownProtection(&Rundown), "opened with %u holders left", Held);
        ExfReleaseRundownProtection(&Rundown);
        Held--;
    }
    HOST_CHECK(KeReadStateEvent(Object));
    return STATUS_SUCCESS;
}

int main(void)
{
    ULONG Holders, Round, Again;

    ExfInitializeRundownProtection(&Rundown);
    for (Holders = 0; Holders < 5; Holders++)
    {
        for (Round = 0; Round < 3; Round++)
        {
            Waits = 0;
            for (Held = 0; Held < Holders; Held++)
                HOST_CHECK(ExfAcquireRundownProtection(&Rundown));
            ExfWaitForRundownProtectionRelease(&Rundown);
            HOST_CHECK(Held == 0 && Waits == (Holders != 0));
            for (Again = 0; Again < 3; Again++)
            {
                HOST_CHECK(!ExfAcquireRundownProtection(&Rundown));
                ExfWaitForRundownProtectionRelease(&Rundown);
                HOST_CHECK_MSG(Waits == (Holders != 0), "a closed rundown waits again");
            }
            ExfReInitializeRundownProtection(&Rundown);
        }
    }
    return HOST_CHECK_DONE();
}
