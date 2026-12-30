/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A scatter/gather list request either fails or reaches the driver, whichever allocation fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hal/halx86/generic/dma.c"
#include "hal/halx86/generic/dmasg.c"
#include <hostrt.h>

#define PAGES 3

static struct
{
    MDL Mdl;
    PFN_NUMBER Pages[PAGES];
} Buffer;
static ADAPTER_OBJECT Adapter;
static DEVICE_OBJECT Device;
static PSCATTER_GATHER_LIST List;
static ULONG Calls;

static VOID NTAPI ListReady(PDEVICE_OBJECT DeviceObject, PIRP Irp, PSCATTER_GATHER_LIST ScatterGather, PVOID Context)
{
    HOST_CHECK(DeviceObject == &Device && Context == &Calls);
    List = ScatterGather;
    Calls++;
}

static ULONG Request(LONG Failing)
{
    ULONG Allocated = HostPoolAllocations, Freed = HostPoolFrees, Made, i;
    NTSTATUS Status;

    List = NULL;
    Calls = 0;
    HostPoolFailAfter = Failing;
    Status = HalGetScatterGatherList(&Adapter, &Device, &Buffer.Mdl, MmGetMdlVirtualAddress(&Buffer.Mdl), PAGES * PAGE_SIZE,
                                     ListReady, &Calls, TRUE);
    HostPoolFailAfter = -1;
    Made = HostPoolAllocations - Allocated;

    HOST_CHECK_MSG(Calls == (NT_SUCCESS(Status) ? 1 : 0), "allocation %d failed: the request returned 0x%x and called the driver %u times",
                   Failing + 1, (unsigned)Status, Calls);
    HOST_CHECK_MSG(NT_SUCCESS(Status) || Status == STATUS_INSUFFICIENT_RESOURCES, "allocation %d failed: 0x%x", Failing + 1,
                   (unsigned)Status);
    if (List)
    {
        HOST_CHECK(List->NumberOfElements == PAGES);
        for (i = 0; i < PAGES; i++)
        {
            HOST_CHECK(List->Elements[i].Address.QuadPart == (LONGLONG)Buffer.Pages[i] << PAGE_SHIFT);
            HOST_CHECK(List->Elements[i].Length == PAGE_SIZE);
        }
        HalPutScatterGatherList(&Adapter, List, TRUE);
    }
    HOST_CHECK(!Adapter.ChannelWaitQueue.Busy);
    HOST_CHECK_MSG(HostPoolAllocations - Allocated == HostPoolFrees - Freed, "allocation %d failed: %u blocks were left allocated",
                   Failing + 1, (HostPoolAllocations - Allocated) - (HostPoolFrees - Freed));
    return Made;
}

int main(void)
{
    ULONG Made, i;

    Buffer.Mdl.Size = sizeof(Buffer);
    Buffer.Mdl.StartVa = (PVOID)(ULONG_PTR)0x10000000;
    Buffer.Mdl.ByteCount = PAGES * PAGE_SIZE;
    for (i = 0; i < PAGES; i++)
        Buffer.Pages[i] = 0x100 + 2 * i;
    Adapter.MasterDevice = TRUE;
    Adapter.ScatterGather = TRUE;
    Adapter.Dma64BitAddresses = TRUE;
    KeInitializeDeviceQueue(&Adapter.ChannelWaitQueue);
    HostIrql = DISPATCH_LEVEL;

    Made = Request(-1);
    HOST_CHECK(Made > 0);
    for (i = 0; i < Made; i++)
        Request((LONG)i);

    HostIrql = PASSIVE_LEVEL;
    return HOST_CHECK_DONE();
}
