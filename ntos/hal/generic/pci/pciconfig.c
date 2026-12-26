/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Persistent mappings of PCI configuration space
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <libernt/drivers/acpi/acpi.h>
#include "ecam.h"

#define HALP_ECAM_BUS_SIZE 0x100000ULL
#define HALP_ECAM_MAX_BUSES 256

typedef struct _HALP_ECAM_BUS
{
    ULONGLONG Physical;
    PUCHAR Virtual;
} HALP_ECAM_BUS, *PHALP_ECAM_BUS;

/*
 * Mapping I/O space is limited to DISPATCH_LEVEL, and configuration space is
 * read at any IRQL. The megabyte of a bus is mapped the first time it is
 * reached, which the bus driver does at PASSIVE_LEVEL, and stays mapped.
 * Entries are only added: Count is published after the entry it covers.
 */
static HALP_ECAM_BUS HalpEcamBuses[HALP_ECAM_MAX_BUSES];
static volatile LONG HalpEcamBusCount;
static KSPIN_LOCK HalpEcamLock;

static
PUCHAR
HalpFindConfigBus(
    _In_ ULONGLONG Physical,
    _In_ LONG Count)
{
    LONG Index;

    ASSERT(Count >= 0);
    ASSERT(Count <= HALP_ECAM_MAX_BUSES);
    for (Index = 0; Index < Count; Index++)
    {
        if (HalpEcamBuses[Index].Physical == Physical)
            return HalpEcamBuses[Index].Virtual;
    }

    return NULL;
}

PVOID
HalpMapConfigSpace(
    _In_ PHYSICAL_ADDRESS PhysicalPage)
{
    ULONGLONG Bus = (ULONGLONG)PhysicalPage.QuadPart & ~(HALP_ECAM_BUS_SIZE - 1);
    ULONG Offset = (ULONG)((ULONGLONG)PhysicalPage.QuadPart - Bus);
    PHYSICAL_ADDRESS BusAddress;
    PUCHAR Virtual, Mapped;
    KIRQL OldIrql;
    LONG Count;

    ASSERT((PhysicalPage.QuadPart & 0xfff) == 0);

    Count = ReadAcquire(&HalpEcamBusCount);
    Virtual = HalpFindConfigBus(Bus, Count);
    if (Virtual)
        return Virtual + Offset;

    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        return NULL;

    BusAddress.QuadPart = (LONGLONG)Bus;
    Mapped = MmMapIoSpace(BusAddress, (SIZE_T)HALP_ECAM_BUS_SIZE, MmNonCached);
    if (!Mapped)
        return NULL;

    KeAcquireSpinLock(&HalpEcamLock, &OldIrql);
    Count = HalpEcamBusCount;
    Virtual = HalpFindConfigBus(Bus, Count);
    if (!Virtual && (Count < HALP_ECAM_MAX_BUSES))
    {
        HalpEcamBuses[Count].Physical = Bus;
        HalpEcamBuses[Count].Virtual = Mapped;
        WriteRelease(&HalpEcamBusCount, Count + 1);
        Virtual = Mapped;
        Mapped = NULL;
    }
    KeReleaseSpinLock(&HalpEcamLock, OldIrql);

    if (Mapped)
        MmUnmapIoSpace(Mapped, (SIZE_T)HALP_ECAM_BUS_SIZE);
    return Virtual ? Virtual + Offset : NULL;
}
