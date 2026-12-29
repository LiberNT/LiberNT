/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that freed fixed-size IRPs refill the I/O manager's lookaside lists
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "ntos/io/iomgr/iopacket.c"
#include <hostrt.h>

static void
TestSize(PGENERAL_LOOKASIDE List, CCHAR First, CCHAR Second)
{
    ULONG Allocations = HostPoolAllocations, Frees = HostPoolFrees;
    PIRP Irp, Reused;

    InitializeSListHead(&List->ListHead);
    List->Type = NonPagedPool;
    List->Depth = 4;
    Irp = IoAllocateIrp(First, FALSE);
    HOST_CHECK(Irp != NULL);
    if (!Irp)
        return;

    HOST_CHECK(HostPoolAllocations == Allocations + 1);
    HOST_CHECK(List->AllocateMisses == 1);
    HOST_CHECK(Irp->AllocationFlags == IRP_ALLOCATED_FIXED_SIZE);
    HOST_CHECK(Irp->Size == IoSizeOfIrp(Second));
    Irp->IoStatus.Information = 42;
    IoFreeIrp(Irp);
    HOST_CHECK(HostPoolFrees == Frees);
    HOST_CHECK(ExQueryDepthSList(&List->ListHead) == 1);

    Reused = IoAllocateIrp(Second, FALSE);
    HOST_CHECK(Reused != NULL);
    if (!Reused)
        return;

    HOST_CHECK(Reused == Irp);
    HOST_CHECK(HostPoolAllocations == Allocations + 1);
    HOST_CHECK(Reused->AllocationFlags == (IRP_ALLOCATED_FIXED_SIZE | IRP_LOOKASIDE_ALLOCATION));
    HOST_CHECK(Reused->StackCount == Second);
    HOST_CHECK(Reused->CurrentLocation == Second + 1);
    HOST_CHECK(Reused->IoStatus.Information == 0);
    IoFreeIrp(Reused);
    HOST_CHECK(HostPoolFrees == Frees);
    HOST_CHECK(List->TotalAllocates == 2);
    HOST_CHECK(List->TotalFrees == 2);

    Irp = IoAllocateIrp(First, TRUE);
    HOST_CHECK(Irp != NULL);
    if (Irp)
    {
        HOST_CHECK(Irp->AllocationFlags & IRP_QUOTA_CHARGED);
        IoFreeIrp(Irp);
        HOST_CHECK(HostPoolFrees == Frees + 1);
        HOST_CHECK(ExQueryDepthSList(&List->ListHead) == 1);
    }
}

static void
Drain(PGENERAL_LOOKASIDE List)
{
    PSLIST_ENTRY Item;

    while ((Item = InterlockedPopEntrySList(&List->ListHead)) != NULL)
        ExFreePoolWithTag(Item, TAG_IRP);
}

int main(void)
{
    PIRP Held[6], Irp;
    ULONG Index, Before;

    TestSize(&IoSmallIrpLookaside, 1, 1);
    TestSize(&IoLargeIrpLookaside, 3, IOP_FIXED_STACK_SIZE);

    Before = HostPoolFrees;
    Irp = IoAllocateIrp(IOP_FIXED_STACK_SIZE + 1, FALSE);
    HOST_CHECK(Irp != NULL);
    if (Irp)
        IoFreeIrp(Irp);
    HOST_CHECK(HostPoolFrees == Before + 1);

    for (Index = 0; Index < RTL_NUMBER_OF(Held); Index++)
    {
        Held[Index] = IoAllocateIrp(1, FALSE);
        HOST_CHECK(Held[Index] != NULL);
    }
    HostPoolFailAfter = 0;
    Irp = IoAllocateIrp(1, FALSE);
    HOST_CHECK(Irp == NULL);
    Before = HostPoolFrees;
    for (Index = 0; Index < RTL_NUMBER_OF(Held); Index++)
        if (Held[Index])
            IoFreeIrp(Held[Index]);
    HOST_CHECK(ExQueryDepthSList(&IoSmallIrpLookaside.ListHead) == 4);
    HOST_CHECK(IoSmallIrpLookaside.FreeMisses == 2);
    HOST_CHECK(HostPoolFrees == Before + 2);
    Drain(&IoSmallIrpLookaside);
    Drain(&IoLargeIrpLookaside);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
