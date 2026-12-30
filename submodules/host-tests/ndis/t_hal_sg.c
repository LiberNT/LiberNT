/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Map and flush chained NDIS buffers through the x86 HAL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hal/halx86/generic/dma.c"
#include "hal/halx86/generic/dmasg.c"
#include <hostrt.h>

#define HIGH_PAGE 0x200000
#define LOW_PAGE 0x2000

typedef struct _BUFFER
{
    MDL Mdl;
    PFN_NUMBER Pages[2];
} BUFFER, *PBUFFER;

typedef struct _SPAN
{
    ULONG64 Address;
    ULONG Bytes;
} SPAN;

static __declspec(align(4096)) UCHAR MapBuffers[0x100000];
static ULONG MapBuffersUsed;
static __declspec(align(4096)) UCHAR Data[4 * PAGE_SIZE];
static BUFFER Header, Empty, Payload;
static DEVICE_OBJECT Device;
static ADAPTER_OBJECT Adapter;
static SPAN Expected[3];
static ULONG ExpectedCount, Calls;
static BOOLEAN Bounced;

PVOID NTAPI
MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Boundary,
                                       MEMORY_CACHING_TYPE CacheType)
{
    PVOID Block = MapBuffers + MapBuffersUsed;

    MapBuffersUsed += (ULONG)Bytes;
    HOST_CHECK(MapBuffersUsed <= sizeof(MapBuffers));
    return Block;
}

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = 0x1000000 + ((PUCHAR)Address - MapBuffers);
    return Physical;
}

static VOID
Describe(PBUFFER Buffer, PBUFFER Next, PUCHAR Va, ULONG Bytes, PFN_NUMBER First, PFN_NUMBER Second)
{
    MmInitializeMdl(&Buffer->Mdl, Va, Bytes);
    MmBuildMdlForNonPagedPool(&Buffer->Mdl);
    Buffer->Mdl.Next = Next ? &Next->Mdl : NULL;
    Buffer->Pages[0] = First;
    Buffer->Pages[1] = Second;
}

/* The device writes through the addresses it was given; the buffers receive it when the list is put back */
static VOID NTAPI
CheckList(PDEVICE_OBJECT DeviceObject, PIRP Irp, PSCATTER_GATHER_LIST List, PVOID Context)
{
    ULONG i;

    Calls++;
    HOST_CHECK(DeviceObject == &Device && Context == &Calls && List->NumberOfElements == ExpectedCount);
    for (i = 0; i < ExpectedCount; i++)
    {
        ULONG64 Address = List->Elements[i].Address.QuadPart;

        HOST_CHECK(List->Elements[i].Length == Expected[i].Bytes);
        if (!Bounced)
        {
            HOST_CHECK_MSG(Address == Expected[i].Address, "element %u is at %llx", i, (unsigned long long)Address);
            continue;
        }
        HOST_CHECK(BYTE_OFFSET(Address) == BYTE_OFFSET(Expected[i].Address));
        HOST_CHECK(Address - 0x1000000 < sizeof(MapBuffers));
        memset(MapBuffers + (Address - 0x1000000), 0xA0 + i, Expected[i].Bytes);
    }
    HalPutScatterGatherList(&Adapter, List, FALSE);
}

static NTSTATUS
Map(PUCHAR Va, ULONG Length)
{
    ULONG Memory = HostPoolAllocations - HostPoolFrees;
    NTSTATUS Status;

    Calls = 0;
    Status = HalBuildScatterGatherList(&Adapter, &Device, &Header.Mdl, Va, Length, CheckList, &Calls, FALSE, NULL, 0);
    HOST_CHECK(Calls == (Status == STATUS_SUCCESS));
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Memory && !Adapter.ChannelWaitQueue.Busy);
    return Status;
}

static VOID
Expect(ULONG Index, ULONG64 Page, ULONG Offset, ULONG Bytes)
{
    Expected[Index].Address = (Page << PAGE_SHIFT) + Offset;
    Expected[Index].Bytes = Bytes;
    ExpectedCount = Index + 1;
}

static BOOLEAN
Filled(PUCHAR Buffer, UCHAR Value, ULONG Bytes)
{
    while (Bytes && *Buffer == Value)
        Buffer++, Bytes--;
    return !Bytes;
}

int main(void)
{
    PADAPTER_OBJECT Master;
    PUCHAR Head = Data + 2 * PAGE_SIZE;

    KeInitializeEvent(&HalpDmaLock, SynchronizationEvent, TRUE);
    Master = HalpDmaAllocateMasterAdapter(TRUE);
    Adapter.MasterAdapter = Master;
    Adapter.MasterDevice = Adapter.Dma32BitAddresses = TRUE;
    Adapter.MapRegistersPerChannel = 16;
    KeInitializeDeviceQueue(&Adapter.ChannelWaitQueue);
    HostIrql = DISPATCH_LEVEL;

    /* A device that takes scattered pages gets the pages themselves */
    Adapter.ScatterGather = TRUE;
    Describe(&Header, &Payload, Head, 4, LOW_PAGE, 0);
    Describe(&Payload, NULL, Data, 153, LOW_PAGE + 7, 0);
    Expect(0, LOW_PAGE, 0, 4);
    Expect(1, LOW_PAGE + 7, 0, 153);
    HOST_CHECK(Map(Head, 157) == STATUS_SUCCESS);

    /* A device that cannot reach them gets map registers, one for each buffer */
    Adapter.ScatterGather = FALSE;
    Adapter.NeedsMapRegisters = Bounced = TRUE;
    Describe(&Header, &Payload, Head, 4, HIGH_PAGE, 0);
    Describe(&Payload, NULL, Data, 153, HIGH_PAGE + 7, 0);
    Expect(0, HIGH_PAGE, 0, 4);
    Expect(1, HIGH_PAGE + 7, 0, 153);
    HOST_CHECK(Map(Head, 157) == STATUS_SUCCESS);
    HOST_CHECK(Filled(Head, 0xA0, 4) && Filled(Head + 4, 0, PAGE_SIZE - 4));
    HOST_CHECK(Filled(Data, 0xA1, 153) && Filled(Data + 153, 0, PAGE_SIZE - 153));
    HOST_CHECK(RtlNumberOfSetBits(Master->MapRegisters) == Master->MapRegisters->SizeOfBitMap - Master->NumberOfMapRegisters);

    /* An empty buffer is passed over, and a buffer whose pages are apart gives two elements */
    Adapter.ScatterGather = TRUE;
    Adapter.NeedsMapRegisters = Bounced = FALSE;
    Describe(&Header, &Empty, Head, 4, LOW_PAGE, 0);
    Describe(&Empty, &Payload, NULL, 0, 0, 0);
    Describe(&Payload, NULL, Data + PAGE_SIZE - 2, 153, LOW_PAGE + 7, LOW_PAGE + 3);
    Expect(0, LOW_PAGE, 1, 3);
    Expect(1, LOW_PAGE + 7, PAGE_SIZE - 2, 2);
    Expect(2, LOW_PAGE + 3, 0, 5);
    HOST_CHECK(Map(Head + 1, 10) == STATUS_SUCCESS);

    HOST_CHECK(Map(Head, 158) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Map(Data + 256, 1) == STATUS_INVALID_PARAMETER);

    Expect(0, LOW_PAGE + 3, 1, 1);
    HOST_CHECK(Map(Data + PAGE_SIZE + 1, 1) == STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
