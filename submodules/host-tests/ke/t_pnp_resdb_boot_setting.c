/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The resource database reports an exclusive range conflict, ignores boot claims under a shared bus window and still checks another device's claim
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpresdb.c"
#include <hostrt.h>

ULONG64 MmGetPhysicalAddressLimit(VOID) { return 0x1000000000ULL; }
BOOLEAN IopDmaDescriptorsConflict(PCM_PARTIAL_RESOURCE_DESCRIPTOR First, PCM_PARTIAL_RESOURCE_DESCRIPTOR Second) { return FALSE; }

static CM_PARTIAL_RESOURCE_DESCRIPTOR MemoryDescriptor(UINT64 Start, ULONG Length, UCHAR Share, USHORT Flags)
{
    CM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    memset(&Descriptor, 0, sizeof(Descriptor));
    Descriptor.Type = CmResourceTypeMemory;
    Descriptor.ShareDisposition = Share;
    Descriptor.Flags = Flags;
    Descriptor.u.Memory.Start.QuadPart = (LONGLONG)Start;
    Descriptor.u.Memory.Length = Length;
    return Descriptor;
}

static PCM_RESOURCE_LIST MakeMemoryList(UINT64 Start, ULONG Length, UCHAR Share, USHORT Flags)
{
    CM_RESOURCE_LIST *List = ExAllocatePoolZero(PagedPool, sizeof(*List), TAG_IO);
    List->Count = 1;
    List->List[0].PartialResourceList.Count = 1;
    List->List[0].PartialResourceList.PartialDescriptors[0] = MemoryDescriptor(Start, Length, Share, Flags);
    return List;
}

int main(void)
{
    static DEVICE_NODE DeviceA, DeviceB, DeviceC, DeviceRoot, DeviceChild;
    PCM_RESOURCE_LIST List;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Candidate, SharedWindow, InsideWindow;

    IopResDbInitialize();
    HOST_CHECK(IopResDbReady);

    /* Device A holds a firmware boot claim on an exclusive range. */
    List = MakeMemoryList(0x30000000, 0x100000, CmResourceShareDeviceExclusive, 0);
    IopResDbReserveBoot(&DeviceA, List);
    ExFreePoolWithTag(List, TAG_IO);

    /* 1. An exclusive range overlapping another device's boot claim is a conflict; AllowBootConflict bypasses it. */
    Candidate = MemoryDescriptor(0x30000000, 0x8000, CmResourceShareDeviceExclusive, 0);
    HOST_CHECK(IopResDbCheckBootDescriptor(&Candidate, &DeviceB, NULL, FALSE) == TRUE);
    HOST_CHECK(IopResDbCheckBootDescriptor(&Candidate, &DeviceB, NULL, TRUE) == FALSE);

    /* 2. A shared bus window may overlap another device's boot setting without a conflict. */
    SharedWindow = MemoryDescriptor(0x2F000000, 0x2000000, CmResourceShareShared, CM_RESOURCE_MEMORY_WINDOW_DECODE);
    HOST_CHECK(IopResDbCheckBootDescriptor(&SharedWindow, &DeviceB, NULL, FALSE) == FALSE);

    /* A shared bus window owned by an ancestor holds a child's exclusive range. */
    DeviceChild.Parent = &DeviceRoot;
    List = MakeMemoryList(0x60000000, 0x1000000, CmResourceShareShared, CM_RESOURCE_MEMORY_WINDOW_DECODE);
    IopResDbReserve(&DeviceRoot, List, NULL);
    ExFreePoolWithTag(List, TAG_IO);
    InsideWindow = MemoryDescriptor(0x60000000, 0x8000, CmResourceShareDeviceExclusive, 0);
    HOST_CHECK(IopResDbCheckBootDescriptor(&InsideWindow, &DeviceChild, NULL, FALSE) == FALSE);

    /* 3. A claim belonging to another device is checked even when boot conflicts are allowed. */
    List = MakeMemoryList(0x40000000, 0x100000, CmResourceShareDeviceExclusive, 0);
    IopResDbReserve(&DeviceC, List, NULL);
    ExFreePoolWithTag(List, TAG_IO);
    Candidate = MemoryDescriptor(0x40000000, 0x8000, CmResourceShareDeviceExclusive, 0);
    HOST_CHECK(IopResDbCheckBootDescriptor(&Candidate, &DeviceB, NULL, FALSE) == TRUE);
    HOST_CHECK(IopResDbCheckBootDescriptor(&Candidate, &DeviceB, NULL, TRUE) == TRUE);
    /* The same device's own claim is not a conflict for its candidate. */
    HOST_CHECK(IopResDbCheckBootDescriptor(&Candidate, &DeviceC, NULL, FALSE) == FALSE);

    IopResDbRelease(&DeviceA);
    IopResDbRelease(&DeviceC);
    IopResDbRelease(&DeviceRoot);

    return HOST_CHECK_DONE();
}
