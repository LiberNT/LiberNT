/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The allocator prefers a free alternative list and relocates flexible settings before keeping a fixed boot address
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpresdb.c"
#include "ntos/io/pnpmgr/pnpresource.c"
#include <hostrt.h>

ULONG64 MmGetPhysicalAddressLimit(VOID) { return 0x1000000000ULL; }

static DEVICE_NODE Other;
static ULONGLONG ReservedStart, ReservedLength;

static IO_RESOURCE_DESCRIPTOR MemoryFixed(ULONGLONG Start, ULONGLONG Length, ULONG Alignment)
{
    IO_RESOURCE_DESCRIPTOR Descriptor;
    memset(&Descriptor, 0, sizeof(Descriptor));
    Descriptor.Type = CmResourceTypeMemory;
    Descriptor.Option = IO_RESOURCE_PREFERRED;
    Descriptor.u.Memory.MinimumAddress.QuadPart = (LONGLONG)Start;
    Descriptor.u.Memory.MaximumAddress.QuadPart = (LONGLONG)(Start + Length - 1);
    Descriptor.u.Memory.Length = Length;
    Descriptor.u.Memory.Alignment = Alignment;
    return Descriptor;
}

static IO_RESOURCE_DESCRIPTOR MemoryRange(ULONGLONG Min, ULONGLONG Max, ULONGLONG Length, ULONG Alignment)
{
    IO_RESOURCE_DESCRIPTOR Descriptor;
    memset(&Descriptor, 0, sizeof(Descriptor));
    Descriptor.Type = CmResourceTypeMemory;
    Descriptor.Option = IO_RESOURCE_PREFERRED;
    Descriptor.u.Memory.MinimumAddress.QuadPart = (LONGLONG)Min;
    Descriptor.u.Memory.MaximumAddress.QuadPart = (LONGLONG)Max;
    Descriptor.u.Memory.Length = (ULONG)Length;
    Descriptor.u.Memory.Alignment = Alignment;
    return Descriptor;
}

static PCM_RESOURCE_LIST BootMemory(ULONGLONG Start, ULONG Length)
{
    CM_RESOURCE_LIST *List = ExAllocatePoolZero(PagedPool, sizeof(*List), TAG_IO_RESOURCE);
    List->Count = 1;
    List->List[0].PartialResourceList.Count = 1;
    List->List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeMemory;
    List->List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Start.QuadPart = (LONGLONG)Start;
    List->List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Length = Length;
    return List;
}

static PIO_RESOURCE_REQUIREMENTS_LIST MakeRequirements(
    const IO_RESOURCE_DESCRIPTOR *List0, ULONG Count0,
    const IO_RESOURCE_DESCRIPTOR *List1, ULONG Count1,
    ULONG AlternativeLists)
{
    ULONG List0Size = FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
                      Count0 * sizeof(IO_RESOURCE_DESCRIPTOR);
    ULONG List1Size = FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
                      Count1 * sizeof(IO_RESOURCE_DESCRIPTOR);
    ULONG Total = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) +
                  List0Size + (AlternativeLists > 1 ? List1Size : 0);
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements = ExAllocatePoolZero(PagedPool, Total, TAG_IO_RESOURCE);
    PIO_RESOURCE_LIST List;

    Requirements->ListSize = Total;
    Requirements->AlternativeLists = AlternativeLists;
    List = &Requirements->List[0];
    List->Count = (USHORT)Count0;
    memcpy(List->Descriptors, List0, Count0 * sizeof(IO_RESOURCE_DESCRIPTOR));
    if (AlternativeLists > 1)
    {
        List = (PIO_RESOURCE_LIST)((PUCHAR)&List->Descriptors[0] +
                                   List->Count * sizeof(IO_RESOURCE_DESCRIPTOR));
        List->Count = (USHORT)Count1;
        memcpy(List->Descriptors, List1, Count1 * sizeof(IO_RESOURCE_DESCRIPTOR));
    }
    return Requirements;
}

static ULONGLONG ResultMemoryStart(PCM_RESOURCE_LIST Result)
{
    return (ULONGLONG)Result->List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Start.QuadPart;
}

static BOOLEAN ResultOverlapsReserved(PCM_RESOURCE_LIST Result)
{
    ULONGLONG Start = ResultMemoryStart(Result);

    return Start < ReservedStart + ReservedLength &&
           ReservedStart < Start + Result->List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Length;
}

/* The firmware's setting of another device */
static VOID Reserve(ULONGLONG Start, ULONG Length)
{
    PCM_RESOURCE_LIST List = BootMemory(Start, Length);

    IopResDbRelease(&Other);
    IopResDbReserveBoot(&Other, List);
    ExFreePoolWithTag(List, TAG_IO_RESOURCE);
    ReservedStart = Start;
    ReservedLength = Length;
}

int main(void)
{
    DEVICE_NODE Node;
    PCM_RESOURCE_LIST Boot;
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements;
    PCM_RESOURCE_LIST Result;
    NTSTATUS Status;
    IO_RESOURCE_DESCRIPTOR List0[1], List1[1];

    memset(&Node, 0, sizeof(Node));
    IopResDbInitialize();
    KeSetEvent(&IopResDbSeededEvent, 0, FALSE);
    Reserve(0x30000000, 0x100000);
    Boot = BootMemory(0x30000000, 0x8000);
    Node.BootResources = Boot;

    /* 1. Conflicting preferred fixed list + free second list: the free list wins, not the boot overlap. */
    List0[0] = MemoryFixed(0x30000000, 0x8000, 0x8000);
    List1[0] = MemoryRange(0x40000000, 0x4000FFFF, 0x8000, 0x8000);
    Requirements = MakeRequirements(List0, 1, List1, 1, 2);
    Result = NULL;
    Status = IopFixupResourceListWithRequirements(Requirements, &Result, &Node, NULL);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Result != NULL && ResultMemoryStart(Result) == 0x40008000);
    HOST_CHECK(Result != NULL && !ResultOverlapsReserved(Result));
    if (Result) ExFreePoolWithTag(Result, TAG_IO_RESOURCE);
    ExFreePoolWithTag(Requirements, TAG_IO_RESOURCE);

    /* 2. Conflicting preferred flexible single descriptor (all placements reserved) + free second list. */
    List0[0] = MemoryRange(0x30000000, 0x3007FFFF, 0x8000, 0x8000);
    Requirements = MakeRequirements(List0, 1, List1, 1, 2);
    Result = NULL;
    Status = IopFixupResourceListWithRequirements(Requirements, &Result, &Node, NULL);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Result != NULL && ResultMemoryStart(Result) == 0x40008000);
    HOST_CHECK(Result != NULL && !ResultOverlapsReserved(Result));
    if (Result) ExFreePoolWithTag(Result, TAG_IO_RESOURCE);
    ExFreePoolWithTag(Requirements, TAG_IO_RESOURCE);

    /* 3. Fixed firmware setting with no alternative keeps its boot address even over the reserved window. */
    List0[0] = MemoryFixed(0x30000000, 0x8000, 0x8000);
    Requirements = MakeRequirements(List0, 1, NULL, 0, 1);
    Result = NULL;
    Status = IopFixupResourceListWithRequirements(Requirements, &Result, &Node, NULL);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Result != NULL && ResultMemoryStart(Result) == 0x30000000);
    HOST_CHECK(Result != NULL && ResultOverlapsReserved(Result));
    if (Result) ExFreePoolWithTag(Result, TAG_IO_RESOURCE);
    ExFreePoolWithTag(Requirements, TAG_IO_RESOURCE);

    /* 4. A flexible bridge window relocates away from the reserved bridge window. */
    ExFreePoolWithTag(Boot, TAG_IO_RESOURCE);
    Boot = BootMemory(0x30000000, 0x100000);
    Node.BootResources = Boot;
    List0[0] = MemoryRange(0x30000000, 0x4FFFFFFF, 0x100000, 0x100000);
    Requirements = MakeRequirements(List0, 1, NULL, 0, 1);
    Result = NULL;
    Status = IopFixupResourceListWithRequirements(Requirements, &Result, &Node, NULL);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Result != NULL && ResultMemoryStart(Result) == 0x4FF00000);
    HOST_CHECK(Result != NULL && !ResultOverlapsReserved(Result));
    if (Result) ExFreePoolWithTag(Result, TAG_IO_RESOURCE);
    ExFreePoolWithTag(Requirements, TAG_IO_RESOURCE);

    /* 5. A flexible single descriptor with other free placements relocates inside its window. */
    ExFreePoolWithTag(Boot, TAG_IO_RESOURCE);
    /* Only the boot placement is blocked */
    Reserve(0x30000000, 0x1000);
    Boot = BootMemory(0x30000000, 0x8000);
    Node.BootResources = Boot;
    List0[0] = MemoryRange(0x30000000, 0x3007FFFF, 0x8000, 0x8000);
    Requirements = MakeRequirements(List0, 1, NULL, 0, 1);
    Result = NULL;
    Status = IopFixupResourceListWithRequirements(Requirements, &Result, &Node, NULL);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Result != NULL && ResultMemoryStart(Result) > 0x30000000);
    HOST_CHECK(Result != NULL && !ResultOverlapsReserved(Result));
    if (Result) ExFreePoolWithTag(Result, TAG_IO_RESOURCE);
    ExFreePoolWithTag(Requirements, TAG_IO_RESOURCE);

    ExFreePoolWithTag(Boot, TAG_IO_RESOURCE);
    return HOST_CHECK_DONE();
}
