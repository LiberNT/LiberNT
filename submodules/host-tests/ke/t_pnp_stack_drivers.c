/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The drivers of a device stack are referenced under the device tree lock into nonpaged storage
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "ntos/io/pnpmgr/pnpstate.c"
#include <hostrt.h>

KSPIN_LOCK IopDeviceTreeLock;
static PDRIVER_OBJECT Slots[2];
static int Locked, Pageable, Violation;

KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    HOST_CHECK(SpinLock == &IopDeviceTreeLock && !Locked);
    Locked = 1;
    return PASSIVE_LEVEL;
}

VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    (void)NewIrql;
    HOST_CHECK(SpinLock == &IopDeviceTreeLock && Locked);
    /* What was written under the lock must not be pageable */
    if (Pageable && (Slots[0] || Slots[1]))
        Violation = 1;
    Locked = 0;
}

PVOID ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    (void)Tag;
    HOST_CHECK(!Locked && NumberOfBytes == sizeof(Slots));
    Pageable = PoolType == PagedPool;
    return Slots;
}

LONG_PTR ObfReferenceObject(PVOID Object)
{
    HOST_CHECK(Locked);
    return ++((PDRIVER_OBJECT)Object)->Size;
}

int main(void)
{
    static DRIVER_OBJECT A, B;
    static DEVICE_OBJECT Top, Middle, Pdo;
    ULONG Count = 99;

    Top.DriverObject = &B;
    Middle.DriverObject = &A;
    Middle.AttachedDevice = &Top;
    HOST_CHECK(!PiReferenceStackDrivers(&Pdo, &Count) && Count == 0);
    Pdo.AttachedDevice = &Middle;
    HOST_CHECK(PiReferenceStackDrivers(&Pdo, &Count) == Slots && Count == 2);
    HOST_CHECK(Slots[0] == &A && Slots[1] == &B && A.Size == 1 && B.Size == 1);
    HOST_CHECK_MSG(!Violation, "driver references written to pageable storage under tree lock");
    return HOST_CHECK_DONE();
}
