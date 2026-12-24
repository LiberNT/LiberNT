/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device behind a bridge keeps the ranges its firmware placed in the bridge's windows, whatever their size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpresdb.c"
#include "ntos/io/pnpmgr/pnpresource.c"
#include <hostrt.h>
#include "memio.h"

#define GB (1ULL << 30)
#define MEMORY CM_RESOURCE_MEMORY_READ_WRITE
#define PREFETCH (CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_PREFETCHABLE)
#define WINDOW CM_RESOURCE_MEMORY_WINDOW_DECODE
#define WINDOW_BASE 0x6000000000ULL

typedef union _LIST
{
    CM_RESOURCE_LIST List;
    UCHAR Bytes[sizeof(CM_RESOURCE_LIST) + 3 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)];
} LIST;

static LONG Allocated;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag) { ++Allocated; return malloc(Size); }
VOID NTAPI ExFreePoolWithTag(PVOID Block, ULONG Tag) { --Allocated; free(Block); }
ULONGLONG NTAPI MmGetPhysicalAddressLimit(VOID) { return 1ULL << 39; }

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    ((PKMUTEX)Object)->OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait) { return 0; }

static VOID
Add(LIST *List, UCHAR Type, USHORT Flags, ULONGLONG Start, ULONGLONG Length)
{
    PCM_PARTIAL_RESOURCE_LIST Partial = &List->List.List[0].PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = &Partial->PartialDescriptors[Partial->Count++];

    List->List.Count = 1;
    Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
    Descriptor->Flags = Flags;
    HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(Descriptor, Type, Length, Start)));
}

/* The bus asks for exactly the range its registers hold */
static NTSTATUS
Pick(PDEVICE_NODE Node, UCHAR Type, USHORT Flags, ULONGLONG Minimum, ULONGLONG Maximum, ULONGLONG Length, PULONGLONG Start)
{
    CM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    IO_RESOURCE_DESCRIPTOR Requirement = {0};
    NTSTATUS Status;

    Requirement.ShareDisposition = CmResourceShareDeviceExclusive;
    Requirement.Flags = Flags;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(&Requirement, Type, Length, Length, Minimum, Maximum)));
    Status = IopPickOneDescriptor(&Requirement, Node, Node, NULL, 0, &Descriptor);
    if (NT_SUCCESS(Status))
        HOST_CHECK(RtlCmDecodeMemIoResource(&Descriptor, Start) == Length && Descriptor.ShareDisposition == CmResourceShareDeviceExclusive);
    return Status;
}

int main(void)
{
    static const ULONGLONG Sizes[] = {0x100000, 2 * GB, 4 * GB, 8 * GB, 16 * GB};
    static DEVICE_NODE Bus, Port, Device, Other;
    BOOLEAN Conflict;
    ULONGLONG Start, Size;
    USHORT Kind;
    ULONG I, Prefetchable;

    IopResDbInitialize();
    Port.Parent = &Bus;
    Device.Parent = Other.Parent = &Port;

    for (I = 0; I < RTL_NUMBER_OF(Sizes); ++I)
        for (Prefetchable = 0; Prefetchable < 2; ++Prefetchable)
        {
            LIST Windows = {0}, Boot = {0}, Taken = {0};

            Size = Sizes[I];
            Kind = Prefetchable ? PREFETCH : MEMORY;
            Add(&Windows, CmResourceTypeMemory, MEMORY | WINDOW, 0x82000000, 0x1000000);
            Add(&Windows, CmResourceTypeMemory, PREFETCH | WINDOW, WINDOW_BASE, 64 * GB);
            HOST_CHECK(IopResDbReserve(&Port, &Windows.List, &Conflict) == STATUS_SUCCESS && !Conflict);

            /* The one window of a bridge above 4 GB is the prefetchable one, so the firmware puts any large range there */
            Add(&Boot, CmResourceTypeMemory, Kind, WINDOW_BASE + 16 * GB, Size);
            Device.BootResources = &Boot.List;
            Start = 0;
            HOST_CHECK_MSG(Pick(&Device, CmResourceTypeMemory, Kind, WINDOW_BASE + 16 * GB, WINDOW_BASE + 16 * GB + Size - 1, Size, &Start) ==
                               STATUS_SUCCESS && Start == WINDOW_BASE + 16 * GB,
                           "size 0x%llx flags 0x%x: 0x%llx", (unsigned long long)Size, Kind, (unsigned long long)Start);

            /* The setting of the firmware comes first where the device could lie elsewhere too */
            Start = 0;
            if (Prefetchable)
                HOST_CHECK(Pick(&Device, CmResourceTypeMemory, Kind, 0, MAXULONGLONG, Size, &Start) == STATUS_SUCCESS &&
                           Start == WINDOW_BASE + 16 * GB);

            /* Not when another device got it, nor when the requirement leaves it out */
            Start = 0;
            if (Prefetchable)
                HOST_CHECK(Pick(&Device, CmResourceTypeMemory, Kind, WINDOW_BASE + 16 * GB + Size, MAXULONGLONG, Size, &Start) == STATUS_SUCCESS &&
                           Start == WINDOW_BASE + 64 * GB - Size);
            Add(&Taken, CmResourceTypeMemory, PREFETCH, WINDOW_BASE + 16 * GB, 0x1000);
            HOST_CHECK(IopResDbReserve(&Other, &Taken.List, &Conflict) == STATUS_SUCCESS && !Conflict);
            HOST_CHECK(Pick(&Device, CmResourceTypeMemory, Kind, WINDOW_BASE + 16 * GB, WINDOW_BASE + 16 * GB + Size - 1, Size, &Start) ==
                       STATUS_CONFLICTING_ADDRESSES);
            if (Prefetchable)
                HOST_CHECK(Pick(&Device, CmResourceTypeMemory, Kind, 0, MAXULONGLONG, Size, &Start) == STATUS_SUCCESS &&
                           Start == WINDOW_BASE + 64 * GB - Size);

            /* Without a setting of the firmware, a range that is not prefetchable stays out of a prefetchable window */
            Device.BootResources = NULL;
            HOST_CHECK(Prefetchable || Pick(&Device, CmResourceTypeMemory, Kind, WINDOW_BASE, WINDOW_BASE + 64 * GB - 1, Size, &Start) ==
                       STATUS_CONFLICTING_ADDRESSES);
            IopResDbRelease(&Other);
            IopResDbRelease(&Port);
            HOST_CHECK(!Allocated);
        }
    return HOST_CHECK_DONE();
}
