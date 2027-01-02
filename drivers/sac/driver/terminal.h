/*
 * PROJECT:     LiberNT Special Administration Console Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the whole driver has only once: its data and the lock of the terminal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

VOID
NTAPI
DeleteGlobalData(VOID);

/* Without this lock nobody reads from the terminal or changes which channel it shows */
FORCEINLINE
VOID
LockTerminal(VOID)
{
    KeWaitForMutexObject(&CurrentChannelLock, Executive, KernelMode, FALSE, NULL);
    NT_VERIFY(InterlockedExchange(&CurrentChannelRefCount, 1) == 0);
}

FORCEINLINE
VOID
UnlockTerminal(VOID)
{
    NT_VERIFY(InterlockedExchange(&CurrentChannelRefCount, 0) == 1);
    KeReleaseMutex(&CurrentChannelLock, FALSE);
}
