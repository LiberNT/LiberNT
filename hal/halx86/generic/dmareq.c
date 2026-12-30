/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DMA requests with a transfer context
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>
#include <dmasg.h>

typedef struct _TRANSFER_CONTEXT
{
    ULONG Version;
    WAIT_CONTEXT_BLOCK Wcb;
} TRANSFER_CONTEXT, *PTRANSFER_CONTEXT;

C_ASSERT(sizeof(TRANSFER_CONTEXT) <= DMA_TRANSFER_CONTEXT_SIZE_V1);

static
NTSTATUS
NTAPI
HalpInitializeDmaTransferContext(
    _In_ PDMA_ADAPTER DmaAdapter,
    _Out_ PVOID DmaTransferContext)
{
    PTRANSFER_CONTEXT TransferContext = DmaTransferContext;

    UNREFERENCED_PARAMETER(DmaAdapter);

    if (!TransferContext)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(TransferContext, DMA_TRANSFER_CONTEXT_SIZE_V1);
    TransferContext->Version = DMA_TRANSFER_CONTEXT_VERSION1;

    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
HalpAllocateAdapterChannelEx(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID DmaTransferContext,
    _In_ ULONG NumberOfMapRegisters,
    _In_ ULONG Flags,
    _In_opt_ PDRIVER_CONTROL ExecutionRoutine,
    _In_opt_ PVOID ExecutionContext,
    _Out_opt_ PVOID *MapRegisterBase)
{
    PTRANSFER_CONTEXT TransferContext = DmaTransferContext;
    BOOLEAN Synchronous = BooleanFlagOn(Flags, DMA_SYNCHRONOUS_CALLBACK);
    PWAIT_CONTEXT_BLOCK Wcb;

    if (!TransferContext || TransferContext->Version != DMA_TRANSFER_CONTEXT_VERSION1)
        return STATUS_INVALID_PARAMETER;
    if (Synchronous ? !ExecutionRoutine && !MapRegisterBase : !ExecutionRoutine || MapRegisterBase)
        return STATUS_INVALID_PARAMETER;

    if (MapRegisterBase)
        *MapRegisterBase = NULL;

    Wcb = &TransferContext->Wcb;
    Wcb->DeviceRoutine = ExecutionRoutine;
    Wcb->DeviceContext = ExecutionContext;
    Wcb->NumberOfMapRegisters = NumberOfMapRegisters;
    Wcb->DeviceObject = DeviceObject;
    Wcb->CurrentIrp = DeviceObject->CurrentIrp;

    return HalpRequestChannel((PADAPTER_OBJECT)DmaAdapter, Wcb, !Synchronous, MapRegisterBase);
}

static
BOOLEAN
NTAPI
HalpCancelAdapterChannel(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID DmaTransferContext)
{
    PTRANSFER_CONTEXT TransferContext = DmaTransferContext;

    UNREFERENCED_PARAMETER(DeviceObject);

    return TransferContext && HalpWithdrawChannelRequest((PADAPTER_OBJECT)DmaAdapter, &TransferContext->Wcb);
}

static
VOID
NTAPI
HalpFreeAdapterObject(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ IO_ALLOCATION_ACTION AllocationAction)
{
    PADAPTER_OBJECT AdapterObject = (PADAPTER_OBJECT)DmaAdapter;

    if (AllocationAction == DeallocateObjectKeepRegisters)
        AdapterObject->NumberOfMapRegisters = 0;
    if (AllocationAction == DeallocateObjectKeepRegisters || AllocationAction == DeallocateObject)
        IoFreeAdapterChannel(AdapterObject);
}

static
NTSTATUS
NTAPI
HalpCancelMappedTransfer(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PVOID DmaTransferContext)
{
    PADAPTER_OBJECT AdapterObject = (PADAPTER_OBJECT)DmaAdapter;

    UNREFERENCED_PARAMETER(DmaTransferContext);

    if (AdapterObject->MasterDevice)
        return STATUS_INVALID_PARAMETER;

    HalpStopSystemDma(AdapterObject);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
HalpConfigureAdapterChannel(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ ULONG FunctionNumber,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(FunctionNumber);
    UNREFERENCED_PARAMETER(Context);

    return STATUS_NOT_IMPLEMENTED;
}

static
NTSTATUS
HalpStartListEx(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID DmaTransferContext,
    _In_ PMDL Mdl,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_ ULONG Flags,
    _In_opt_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_opt_ PVOID Context,
    _In_ BOOLEAN WriteToDevice,
    _In_opt_ PVOID ScatterGatherBuffer,
    _In_ ULONG ScatterGatherLength,
    _In_opt_ PDMA_COMPLETION_ROUTINE DmaCompletionRoutine,
    _Out_opt_ PSCATTER_GATHER_LIST *ScatterGatherList)
{
    BOOLEAN Synchronous = BooleanFlagOn(Flags, DMA_SYNCHRONOUS_CALLBACK);

    if (!DmaTransferContext)
        return STATUS_INVALID_PARAMETER;
    if (!ExecutionRoutine && (!Synchronous || !ScatterGatherList))
        return STATUS_INVALID_PARAMETER;
    if (DmaCompletionRoutine)
        return STATUS_NOT_SUPPORTED;

    if (ScatterGatherList)
        *ScatterGatherList = NULL;

    Mdl = HalpFindTransferMdl(Mdl, &Offset);
    if (!Mdl)
        return STATUS_INVALID_PARAMETER;

    /* TODO: CancelAdapterChannel does not find a list request that waits */
    return HalpStartListRequest((PADAPTER_OBJECT)DmaAdapter,
                                DeviceObject,
                                Mdl,
                                (PUCHAR)MmGetMdlVirtualAddress(Mdl) + Offset,
                                Length,
                                ExecutionRoutine,
                                Context,
                                WriteToDevice,
                                ScatterGatherBuffer,
                                ScatterGatherLength,
                                !Synchronous,
                                ScatterGatherList);
}

static
NTSTATUS
NTAPI
HalpBuildScatterGatherListEx(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID DmaTransferContext,
    _In_ PMDL Mdl,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_ ULONG Flags,
    _In_opt_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_opt_ PVOID Context,
    _In_ BOOLEAN WriteToDevice,
    _In_ PVOID ScatterGatherBuffer,
    _In_ ULONG ScatterGatherLength,
    _In_opt_ PDMA_COMPLETION_ROUTINE DmaCompletionRoutine,
    _In_opt_ PVOID CompletionContext,
    _Out_opt_ PVOID ScatterGatherList)
{
    UNREFERENCED_PARAMETER(CompletionContext);

    if (!ScatterGatherBuffer)
        return STATUS_INVALID_PARAMETER;

    return HalpStartListEx(DmaAdapter,
                           DeviceObject,
                           DmaTransferContext,
                           Mdl,
                           Offset,
                           Length,
                           Flags,
                           ExecutionRoutine,
                           Context,
                           WriteToDevice,
                           ScatterGatherBuffer,
                           ScatterGatherLength,
                           DmaCompletionRoutine,
                           ScatterGatherList);
}

static
NTSTATUS
NTAPI
HalpGetScatterGatherListEx(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID DmaTransferContext,
    _In_ PMDL Mdl,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_ ULONG Flags,
    _In_opt_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_opt_ PVOID Context,
    _In_ BOOLEAN WriteToDevice,
    _In_opt_ PDMA_COMPLETION_ROUTINE DmaCompletionRoutine,
    _In_opt_ PVOID CompletionContext,
    _Out_opt_ PSCATTER_GATHER_LIST *ScatterGatherList)
{
    UNREFERENCED_PARAMETER(CompletionContext);

    return HalpStartListEx(DmaAdapter,
                           DeviceObject,
                           DmaTransferContext,
                           Mdl,
                           Offset,
                           Length,
                           Flags,
                           ExecutionRoutine,
                           Context,
                           WriteToDevice,
                           NULL,
                           0,
                           DmaCompletionRoutine,
                           ScatterGatherList);
}

static
NTSTATUS
NTAPI
HalpFlushDmaBuffer(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PMDL Mdl,
    _In_ BOOLEAN ReadOperation)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(Mdl);
    UNREFERENCED_PARAMETER(ReadOperation);

    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
HalpJoinDmaDomain(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ HANDLE DomainHandle)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(DomainHandle);

    /* TODO: DMA domains */
    return STATUS_NOT_SUPPORTED;
}

static
NTSTATUS
NTAPI
HalpLeaveDmaDomain(
    _In_ PDMA_ADAPTER DmaAdapter)
{
    UNREFERENCED_PARAMETER(DmaAdapter);

    return STATUS_NOT_SUPPORTED;
}

static
HANDLE
NTAPI
HalpGetDmaDomain(
    _In_ PDMA_ADAPTER DmaAdapter)
{
    UNREFERENCED_PARAMETER(DmaAdapter);

    return NULL;
}

CODE_SEG("INIT")
VOID
HalpAddRequestOperations(
    _Inout_ PDMA_OPERATIONS Operations)
{
    Operations->InitializeDmaTransferContext = HalpInitializeDmaTransferContext;
    Operations->AllocateAdapterChannelEx = HalpAllocateAdapterChannelEx;
    Operations->CancelAdapterChannel = HalpCancelAdapterChannel;
    Operations->FreeAdapterObject = HalpFreeAdapterObject;
    Operations->CancelMappedTransfer = HalpCancelMappedTransfer;
    Operations->ConfigureAdapterChannel = HalpConfigureAdapterChannel;
    Operations->BuildScatterGatherListEx = HalpBuildScatterGatherListEx;
    Operations->GetScatterGatherListEx = HalpGetScatterGatherListEx;
    Operations->FlushDmaBuffer = HalpFlushDmaBuffer;
    Operations->JoinDmaDomain = HalpJoinDmaDomain;
    Operations->LeaveDmaDomain = HalpLeaveDmaDomain;
    Operations->GetDmaDomain = HalpGetDmaDomain;
}
