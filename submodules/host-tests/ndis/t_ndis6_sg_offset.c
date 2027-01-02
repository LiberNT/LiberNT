/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NdisMAllocateNetBufferSGList maps from the start of the current MDL
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho
 *
 * The list is documented to start at the beginning of the MDL in CurrentMdl; the driver skips CurrentMdlOffset bytes itself.
 */

#include "drivers/network/ndis/ndis/60io.c"
#include <hostrt.h>

static NDIS6_ADAPTER_EXT Ext;
static DMA_ADAPTER Dma;
static DMA_OPERATIONS Operations;

static ULONG DmaCalls, HandlerCalls;
static PMDL MappedMdl;
static PVOID MappedCurrentVa;
static ULONG MappedLength;
static BOOLEAN MappedWriteToDevice;
static SCATTER_GATHER_LIST SgList;
static PSCATTER_GATHER_LIST HandledList;
static PVOID HandledContext;
static ULONG MapContext;
static DECLSPEC_ALIGN(PAGE_SIZE) UCHAR MdlBuffer[8192];

static NTSTATUS NTAPI FakeGetScatterGatherList(PDMA_ADAPTER DmaAdapter, PDEVICE_OBJECT DeviceObject, PMDL Mdl,
                                                PVOID CurrentVa, ULONG Length,
                                                PDRIVER_LIST_CONTROL ExecutionRoutine, PVOID Context,
                                                BOOLEAN WriteToDevice)
{
    (void)DmaAdapter;
    DmaCalls++;
    MappedMdl = Mdl;
    MappedCurrentVa = CurrentVa;
    MappedLength = Length;
    MappedWriteToDevice = WriteToDevice;
    ExecutionRoutine(DeviceObject, NULL, &SgList, Context);
    return STATUS_SUCCESS;
}

static VOID NTAPI FakeProcessSGListHandler(PDEVICE_OBJECT DeviceObject, PVOID Reserved,
                                            PSCATTER_GATHER_LIST List, PVOID Context)
{
    (void)DeviceObject; (void)Reserved;
    HandlerCalls++;
    HandledList = List;
    HandledContext = Context;
}

static VOID Map(const char *Name, ULONG Offset, ULONG DataLength, NDIS_STATUS ExpectedStatus)
{
    MDL Mdl;
    NET_BUFFER NetBuffer;
    NDIS_STATUS Status;

    RtlZeroMemory(&Mdl, sizeof(Mdl));
    RtlZeroMemory(&NetBuffer, sizeof(NetBuffer));
    Mdl.StartVa = MdlBuffer;
    Mdl.ByteOffset = 0x40;
    Mdl.ByteCount = 4096;
    NetBuffer.CurrentMdl = &Mdl;
    NetBuffer.CurrentMdlOffset = Offset;
    NetBuffer.DataLength = DataLength;

    DmaCalls = HandlerCalls = 0;
    MappedMdl = NULL;
    MappedCurrentVa = NULL;
    MappedLength = 0;
    MappedWriteToDevice = FALSE;
    HandledList = NULL;
    HandledContext = NULL;

    Status = NdisMAllocateNetBufferSGList(&Ext, &NetBuffer, &MapContext, 1, NULL, 0);
    HOST_CHECK_MSG(Status == ExpectedStatus, "%s: the allocation returned 0x%08lx", Name, (ULONG)Status);
    if (ExpectedStatus == NDIS_STATUS_SUCCESS)
    {
        HOST_CHECK_MSG(DmaCalls == 1, "%s: the DMA adapter got %lu calls", Name, DmaCalls);
        HOST_CHECK_MSG(MappedMdl == NetBuffer.CurrentMdl, "%s: the DMA adapter got a different MDL", Name);
        HOST_CHECK_MSG(MappedCurrentVa == MmGetMdlVirtualAddress(&Mdl),
                       "%s: the DMA virtual address includes the MDL offset", Name);
        HOST_CHECK_MSG(MappedLength == Offset + DataLength, "%s: the DMA length is %lu instead of %lu", Name,
                       MappedLength, Offset + DataLength);
        HOST_CHECK_MSG(MappedWriteToDevice == TRUE, "%s: the DMA direction is not write to device", Name);
        HOST_CHECK_MSG(HandlerCalls == 1, "%s: the SG list handler got %lu calls", Name, HandlerCalls);
        HOST_CHECK_MSG(HandledList == &SgList, "%s: the handler got a different SG list", Name);
        HOST_CHECK_MSG(HandledContext == &MapContext, "%s: the handler got a different context", Name);
    }
    else
    {
        HOST_CHECK_MSG(DmaCalls == 0, "%s: the DMA adapter got %lu calls", Name, DmaCalls);
        HOST_CHECK_MSG(HandlerCalls == 0, "%s: the SG list handler got %lu calls", Name, HandlerCalls);
    }
}

int main(void)
{
    HostIrql = DISPATCH_LEVEL;
    Ext.DmaAdapter = &Dma;
    Dma.DmaOperations = &Operations;
    Operations.GetScatterGatherList = FakeGetScatterGatherList;
    Ext.SgDescriptionValid = TRUE;
    Ext.SgDescription.ProcessSGListHandler = FakeProcessSGListHandler;

    Map("offset 0", 0, 100, NDIS_STATUS_SUCCESS);
    Map("offset 64", 64, 100, NDIS_STATUS_SUCCESS);
    Map("offset 38", 38, 1500, NDIS_STATUS_SUCCESS);
    Map("offset 1", 1, 1, NDIS_STATUS_SUCCESS);
    Map("zero length", 0, 0, NDIS_STATUS_INVALID_PARAMETER);
    Map("overflow", 64, MAXULONG - 10, NDIS_STATUS_INVALID_PARAMETER);
    return HOST_CHECK_DONE();
}
