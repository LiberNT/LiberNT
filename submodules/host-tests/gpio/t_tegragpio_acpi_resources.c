/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Tegra GPIO driver takes the controller from ACPI resources that split it into windows per bank
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/base/tegragpio/tegragpio.c"
#include <hostrt.h>
#include <hostwdf.h>

typedef struct
{
    ULONG Count;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Descriptors[32];
} RESOURCE_LIST;

static const char *Scenario;
static LONGLONG MappedStart;
static ULONG MappedLength;
static ULONG Registers[0x1000 / sizeof(ULONG)];

static ULONG NTAPI
ResourceCount(PWDF_DRIVER_GLOBALS Globals, WDFCMRESLIST List)
{
    return ((RESOURCE_LIST *)List)->Count;
}

static PCM_PARTIAL_RESOURCE_DESCRIPTOR NTAPI
ResourceDescriptor(PWDF_DRIVER_GLOBALS Globals, WDFCMRESLIST List, ULONG Index)
{
    RESOURCE_LIST *Resources = (RESOURCE_LIST *)List;

    return Index < Resources->Count ? &Resources->Descriptors[Index] : NULL;
}

PVOID NTAPI
MmMapIoSpace(PHYSICAL_ADDRESS Start, SIZE_T Length, MEMORY_CACHING_TYPE Cache)
{
    HOST_CHECK(Cache == MmNonCached && Length <= sizeof(Registers));
    MappedStart = Start.QuadPart;
    MappedLength = (ULONG)Length;
    return Registers;
}

VOID NTAPI
MmUnmapIoSpace(PVOID Base, SIZE_T Length)
{
    MappedLength = 0;
}

static void AddMemory(RESOURCE_LIST *List, LONGLONG Start, ULONG Length)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = &List->Descriptors[List->Count++];
    Resource->Type = CmResourceTypeMemory;
    Resource->u.Memory.Start.QuadPart = Start;
    Resource->u.Memory.Length = Length;
}

static void AddInterrupt(RESOURCE_LIST *List, ULONG Vector)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = &List->Descriptors[List->Count++];
    Resource->Type = CmResourceTypeInterrupt;
    Resource->u.Interrupt.Vector = Vector;
}

static NTSTATUS
Prepare(TEGRAGPIO_CONTEXT *Context, RESOURCE_LIST *List)
{
    MappedStart = 0;
    MappedLength = 0;
    return TegraGpioPrepareController(NULL, Context, (WDFCMRESLIST)List, (WDFCMRESLIST)List);
}

static void
Expect(NTSTATUS Status, NTSTATUS WantStatus, LONGLONG WantStart, ULONG WantLength)
{
    HOST_CHECK_MSG(Status == WantStatus, "%s: status 0x%x", Scenario, (unsigned)Status);
    HOST_CHECK_MSG(MappedStart == WantStart && MappedLength == WantLength, "%s: mapped 0x%llx+0x%x", Scenario,
                   MappedStart, (unsigned)MappedLength);
}

int
main(void)
{
    static const ULONG SurfaceIrq[8] = { 0x40, 0x41, 0x42, 0x43, 0x57, 0x77, 0x79, 0x9D };
    TEGRAGPIO_CONTEXT Context;
    RESOURCE_LIST List;
    NTSTATUS Status;
    ULONG Bank;

    HostWdfSet(WdfCmResourceListGetCount, ResourceCount);
    HostWdfSet(WdfCmResourceListGetDescriptor, ResourceDescriptor);

    /* Surface RT \_SB.GPIO _CRS: per bank Memory32Fixed(base, 0x80), Memory32Fixed(base + 0x80, 0x80), Interrupt */
    Scenario = "Surface RT ACPI windows";
    memset(&List, 0, sizeof(List));
    for (Bank = 0; Bank < 8; Bank++)
    {
        AddMemory(&List, 0x6000D000 + Bank * 0x100, 0x80);
        AddMemory(&List, 0x6000D080 + Bank * 0x100, 0x80);
        AddInterrupt(&List, SurfaceIrq[Bank]);
    }
    Status = Prepare(&Context, &List);
    Expect(Status, STATUS_SUCCESS, 0x6000D000, 0x800);
    for (Bank = 0; Bank < 8; Bank++)
    {
        HOST_CHECK_MSG(Context.BankInterrupt[Bank] == Bank * 3 + 2, "%s: bank %u interrupt resource %u", Scenario,
                       (unsigned)Bank, (unsigned)Context.BankInterrupt[Bank]);
    }

    Scenario = "device tree single window";
    memset(&List, 0, sizeof(List));
    AddMemory(&List, 0x6000D000, 0x1000);
    AddInterrupt(&List, 0x40);
    Status = Prepare(&Context, &List);
    Expect(Status, STATUS_SUCCESS, 0x6000D000, 0x1000);

    Scenario = "windows with a gap";
    memset(&List, 0, sizeof(List));
    AddMemory(&List, 0x6000D000, 0x80);
    AddMemory(&List, 0x6000D100, 0x700);
    AddInterrupt(&List, 0x40);
    Status = Prepare(&Context, &List);
    Expect(Status, STATUS_DEVICE_CONFIGURATION_ERROR, 0, 0);

    Scenario = "too short";
    memset(&List, 0, sizeof(List));
    AddMemory(&List, 0x6000D000, 0x400);
    AddInterrupt(&List, 0x40);
    Status = Prepare(&Context, &List);
    Expect(Status, STATUS_DEVICE_CONFIGURATION_ERROR, 0, 0);

    return HOST_CHECK_DONE();
}
