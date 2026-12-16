/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Cache of the PCI interrupt routes that the ACPI driver answers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <libernt/hal/acpi_pci.h>
#include "pciroutecache.h"

extern PHAL_ACPI_PCI_ROUTE_QUERY HalpArm64PciRouteQueryCallback;

/*
 * Cache of ACPI _PRT interrupt-routing answers.
 *
 * HalGetPciConfigDataByOffset looks a route up on every full-header read, and a display
 * miniport issues hundreds of those during StartDevice alone.  Each one was
 * walking the ACPI namespace to evaluate _PRT, which dominated the cost of a
 * config read -- around a millisecond each, turning driver start-up into
 * seconds of nothing but interrupt-routing lookups it had already done.
 *
 * PCI interrupt routing is fixed by firmware before the OS runs and cannot
 * change while it is running, so the same (segment, bus, device, function, pin)
 * always resolves to the same GSI.  Caching it is not an optimisation that
 * risks staleness; there is nothing that could go stale.
 *
 * Negative answers are cached too.  A device with no _PRT entry is the case
 * that costs the most -- the walk searches the whole table and finds nothing --
 * and repeating it is pure waste.
 */
#define HALP_PRT_CACHE_MAX 64

typedef struct _HALP_PRT_CACHE_ENTRY
{
    USHORT Segment;
    UCHAR  Bus;
    UCHAR  Device;
    UCHAR  Function;
    UCHAR  Pin;
    LONG    Valid;
    BOOLEAN Found;      /* ...and that answer is "there is a _PRT entry" */
    ULONG  Gsi;
    UCHAR  Polarity;
    UCHAR  Trigger;
} HALP_PRT_CACHE_ENTRY;

static HALP_PRT_CACHE_ENTRY HalpArm64PrtCache[HALP_PRT_CACHE_MAX];
static volatile LONG HalpArm64PrtCacheCount;

BOOLEAN
HalpArm64QueryPciRouteCached(
    _In_ USHORT Segment,
    _In_ UCHAR Bus,
    _In_ UCHAR Device,
    _In_ UCHAR Function,
    _In_ UCHAR Pin,
    _Out_ PULONG Gsi,
    _Out_ PUCHAR Polarity,
    _Out_ PUCHAR Trigger)
{
    HALP_PRT_CACHE_ENTRY *Entry;
    BOOLEAN Found;
    LONG Count;
    LONG Index;

    Count = ReadAcquire(&HalpArm64PrtCacheCount);
    for (Index = 0; Index < Count; ++Index)
    {
        Entry = &HalpArm64PrtCache[Index];
        if (ReadAcquire(&Entry->Valid) && Entry->Segment == Segment && Entry->Bus == Bus &&
            Entry->Device == Device && Entry->Function == Function && Entry->Pin == Pin)
        {
            if (!Entry->Found)
                return FALSE;
            *Gsi = Entry->Gsi;
            *Polarity = Entry->Polarity;
            *Trigger = Entry->Trigger;
            return TRUE;
        }
    }

    Found = HalpArm64PciRouteQueryCallback(Segment, Bus, Device, Function, Pin,
                                           Gsi, Polarity, Trigger);

    /*
     * Record it if there is room.  A full cache simply stops caching rather
     * than evicting: the table is sized well past the number of interrupt-using
     * PCI functions any real machine presents, so reaching the end means
     * something is enumerating far more than expected and silently discarding
     * earlier answers would only hide that.
     */
    do
    {
        Index = ReadAcquire(&HalpArm64PrtCacheCount);
        if (Index >= HALP_PRT_CACHE_MAX)
            return Found;
    } while (InterlockedCompareExchange(&HalpArm64PrtCacheCount, Index + 1, Index) != Index);

    Entry = &HalpArm64PrtCache[Index];
    Entry->Segment = Segment;
    Entry->Bus = Bus;
    Entry->Device = Device;
    Entry->Function = Function;
    Entry->Pin = Pin;
    Entry->Found = Found;
    if (Found)
    {
        Entry->Gsi = *Gsi;
        Entry->Polarity = *Polarity;
        Entry->Trigger = *Trigger;
    }
    WriteRelease(&Entry->Valid, TRUE);
    return Found;
}
