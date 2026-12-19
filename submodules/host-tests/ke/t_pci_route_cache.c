/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two PCI interrupt route lookups that miss at once record their routes in slots of their own
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/hal/armcommon/pciroutecache.c"
#include <hostrt.h>
#include <sys/mman.h>

#define PAGE 0x4000

PHAL_ACPI_PCI_ROUTE_QUERY HalpArm64PciRouteQueryCallback;

static PULONG GuardedGsi;
static int Queries;

static ULONG Gsi(UCHAR Device)
{
    return 0x100 + Device;
}

/* Device 1 is asked for with its result on a page that can be accessed here but not where its slot is filled */
static BOOLEAN NTAPI RouteQuery(ULONG Segment, UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Route,
                                PUCHAR Polarity, PUCHAR Trigger)
{
    Queries++;
    *Route = Gsi(Device);
    *Polarity = Device;
    *Trigger = Function;
    if (Route == GuardedGsi)
        mprotect(GuardedGsi, PAGE, PROT_NONE);
    return TRUE;
}

static BOOLEAN Lookup(UCHAR Device, PULONG Route)
{
    UCHAR Polarity = 0, Trigger = 0;

    return HalpArm64QueryPciRouteCached(0, 1, Device, 2, 1, Route, &Polarity, &Trigger) && Polarity == Device && Trigger == 2;
}

/* The other processor looks device 2 up while device 1's slot is half filled */
static BOOLEAN OtherProcessor(PVOID Address)
{
    ULONG Route;

    mprotect(GuardedGsi, PAGE, PROT_READ | PROT_WRITE);
    Lookup(2, &Route);
    return TRUE;
}

static VOID Race(int Filled)
{
    int Index, Device;
    ULONG Route;

    RtlZeroMemory(HalpArm64PrtCache, sizeof(HalpArm64PrtCache));
    HalpArm64PrtCacheCount = 0;
    for (Index = 0; Index < Filled; Index++)
        Lookup((UCHAR)(10 + Index), &Route);
    HostFaultHook = OtherProcessor;
    Lookup(1, GuardedGsi);
    HostFaultHook = NULL;
    HOST_CHECK_MSG(*GuardedGsi == Gsi(1), "the first lookup returned GSI 0x%X", (unsigned)*GuardedGsi);
    HOST_CHECK_MSG((ULONG)HalpArm64PrtCacheCount <= HALP_PRT_CACHE_MAX, "the cache counts %d slots of %d",
                   (int)HalpArm64PrtCacheCount, HALP_PRT_CACHE_MAX);
    for (Device = 1; Device <= 2 && (ULONG)HalpArm64PrtCacheCount <= HALP_PRT_CACHE_MAX; Device++)
    {
        Route = 0;
        HOST_CHECK_MSG(Lookup((UCHAR)Device, &Route) && Route == Gsi((UCHAR)Device),
                       "%d cached routes: device %d got GSI 0x%X", Filled, Device, (unsigned)Route);
    }
}

int main(void)
{
    ULONG Route;

    HalpArm64PciRouteQueryCallback = RouteQuery;
    GuardedGsi = mmap(NULL, PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

    Race(0);
    Queries = 0;
    Lookup(1, &Route);
    Lookup(2, &Route);
    HOST_CHECK_MSG(!Queries, "%d of the 2 routes were not cached", Queries);
    Race(HALP_PRT_CACHE_MAX - 1);
    return HOST_CHECK_DONE();
}
