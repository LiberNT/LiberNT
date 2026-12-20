/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Interrupt lock stand-ins shared by the PS/2 tests: the lock is a flag the tests can check
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <hostrt.h>
#include <stdio.h>

static int Locked;

KIRQL KeAcquireInterruptSpinLock(PKINTERRUPT Interrupt)
{
    HOST_CHECK(Interrupt && !Locked);
    Locked = 1;
    return DISPATCH_LEVEL;
}

VOID KeReleaseInterruptSpinLock(PKINTERRUPT Interrupt, KIRQL OldIrql)
{
    HOST_CHECK(Interrupt && OldIrql == DISPATCH_LEVEL && Locked);
    Locked = 0;
}

BOOLEAN i8042AcquireInterrupt(PPORT_DEVICE_EXTENSION DeviceExtension, PI8042_INTERRUPT_LOCK Lock)
{
    Lock->Interrupt = DeviceExtension->HighestDIRQLInterrupt;
    if (!Lock->Interrupt)
        return FALSE;
    Lock->TableIrql = DISPATCH_LEVEL;
    Lock->InterruptIrql = KeAcquireInterruptSpinLock(Lock->Interrupt);
    return TRUE;
}

VOID i8042ReleaseInterrupt(PPORT_DEVICE_EXTENSION DeviceExtension, PI8042_INTERRUPT_LOCK Lock)
{
    (void)DeviceExtension;
    KeReleaseInterruptSpinLock(Lock->Interrupt, Lock->InterruptIrql);
}
