/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DMA scatter/gather list operations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>
#include <dmasg.h>

typedef struct _DMA_LIST_REQUEST
{
    WAIT_CONTEXT_BLOCK Wcb;
    PADAPTER_OBJECT AdapterObject;
    PMDL Mdl;
    PUCHAR CurrentVa;
    ULONG Length;
    ULONG MapRegisterCount;
    PVOID MapRegisterBase;
    PMDL MappedMdl;
    PDRIVER_LIST_CONTROL ExecutionRoutine;
    PVOID Context;
    BOOLEAN WriteToDevice;
    BOOLEAN CallerBuffer;
    SCATTER_GATHER_LIST List;
} DMA_LIST_REQUEST, *PDMA_LIST_REQUEST;

static
ULONG
HalpMdlBytesFrom(
    _In_ PMDL Mdl,
    _In_ PUCHAR Va)
{
    ULONG_PTR Offset = (ULONG_PTR)Va - (ULONG_PTR)MmGetMdlVirtualAddress(Mdl);

    return Offset < MmGetMdlByteCount(Mdl) ? MmGetMdlByteCount(Mdl) - (ULONG)Offset : 0;
}

static
PMDL
HalpFindMdl(
    _In_opt_ PMDL Mdl,
    _In_ PUCHAR Va)
{
    while (Mdl && !HalpMdlBytesFrom(Mdl, Va))
        Mdl = Mdl->Next;

    return Mdl;
}

static
VOID
HalpAdvancePosition(
    _Inout_ PMDL *Mdl,
    _Inout_ PUCHAR *Va,
    _In_ ULONG Bytes)
{
    if (Bytes < HalpMdlBytesFrom(*Mdl, *Va))
    {
        *Va += Bytes;
        return;
    }

    do
    {
        *Mdl = (*Mdl)->Next;
    } while (*Mdl && !MmGetMdlByteCount(*Mdl));

    if (*Mdl)
        *Va = MmGetMdlVirtualAddress(*Mdl);
}

static
PVOID
HalpNextMapRegisters(
    _In_opt_ PVOID MapRegisterBase,
    _In_ PUCHAR Va,
    _In_ ULONG Bytes)
{
    PROS_MAP_REGISTER_ENTRY Registers;

    if (!((ULONG_PTR)MapRegisterBase & MAP_BASE_SW_SG))
        return MapRegisterBase;

    Registers = (PROS_MAP_REGISTER_ENTRY)((ULONG_PTR)MapRegisterBase & ~MAP_BASE_SW_SG);
    Registers += ADDRESS_AND_SIZE_TO_SPAN_PAGES(Va, Bytes);
    return (PVOID)((ULONG_PTR)Registers | MAP_BASE_SW_SG);
}

static
PVOID
HalpFindMapRegister(
    _In_ PDMA_LIST_REQUEST Request,
    _In_opt_ PVOID MapRegisterBase,
    _In_ PHYSICAL_ADDRESS LogicalAddress)
{
    PROS_MAP_REGISTER_ENTRY Registers = MapRegisterBase;
    ULONG Index;

    if (!MapRegisterBase || ((ULONG_PTR)MapRegisterBase & MAP_BASE_SW_SG))
        return MapRegisterBase;

    for (Index = 0; Index < Request->MapRegisterCount; Index++)
    {
        if ((ULONGLONG)(LogicalAddress.QuadPart - Registers[Index].PhysicalAddress.QuadPart) < PAGE_SIZE)
            return &Registers[Index];
    }

    return MapRegisterBase;
}

static
ULONG
HalpCountPages(
    _In_opt_ PMDL Mdl,
    _In_ PUCHAR Va,
    _Inout_ PULONG Length)
{
    ULONG Bytes, Pages = 0;

    while (Mdl && *Length)
    {
        Bytes = min(HalpMdlBytesFrom(Mdl, Va), *Length);
        Pages += (ULONG)ADDRESS_AND_SIZE_TO_SPAN_PAGES(Va, Bytes);
        *Length -= Bytes;
        HalpAdvancePosition(&Mdl, &Va, Bytes);
    }

    return Pages;
}

static
ULONG
HalpListRequestSize(
    _In_ ULONG Pages)
{
    return sizeof(DMA_LIST_REQUEST) + max(Pages, 1) * sizeof(SCATTER_GATHER_ELEMENT);
}

static
VOID
HalpFillList(
    _Inout_ PDMA_LIST_REQUEST Request,
    _In_opt_ PVOID MapRegisterBase)
{
    PSCATTER_GATHER_ELEMENT Element = Request->List.Elements;
    PMDL Mdl = Request->Mdl;
    PUCHAR Va = Request->CurrentVa;
    ULONG Remaining = Request->Length;

    Request->MapRegisterBase = MapRegisterBase;

    while (Remaining)
    {
        ASSERT(Element < &Request->List.Elements[Request->MapRegisterCount]);

        Element->Length = min(HalpMdlBytesFrom(Mdl, Va), Remaining);
        Element->Reserved = 0;
        Element->Address = IoMapTransfer(Request->AdapterObject,
                                         Mdl,
                                         MapRegisterBase,
                                         Va,
                                         &Element->Length,
                                         Request->WriteToDevice);

        Remaining -= Element->Length;
        MapRegisterBase = HalpNextMapRegisters(MapRegisterBase, Va, Element->Length);
        HalpAdvancePosition(&Mdl, &Va, Element->Length);
        Element++;
    }

    Request->List.NumberOfElements = (ULONG)(Element - Request->List.Elements);
    Request->List.Reserved = (ULONG_PTR)Request;
}

static
IO_ALLOCATION_ACTION
NTAPI
HalpBuildListCallback(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID Context)
{
    PDMA_LIST_REQUEST Request = Context;

    HalpFillList(Request, MapRegisterBase);
    Request->ExecutionRoutine(DeviceObject, Irp, &Request->List, Request->Context);

    return DeallocateObjectKeepRegisters;
}

static
VOID
HalpFreeMappedMdl(
    _Inout_ PDMA_LIST_REQUEST Request)
{
    PMDL Mdl;

    while (Request->MappedMdl)
    {
        Mdl = Request->MappedMdl;
        Request->MappedMdl = Mdl->Next;
        if (Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA)
            MmUnmapLockedPages(Mdl->MappedSystemVa, Mdl);
        IoFreeMdl(Mdl);
    }
}

NTSTATUS
NTAPI
HalCalculateScatterGatherListSize(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_opt_ PMDL Mdl,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _Out_ PULONG ScatterGatherListSize,
    _Out_opt_ PULONG NumberOfMapRegisters)
{
    ULONG Pages;

    UNREFERENCED_PARAMETER(AdapterObject);

    if (Mdl)
    {
        Pages = HalpCountPages(HalpFindMdl(Mdl, CurrentVa), CurrentVa, &Length);
        if (Length)
            return STATUS_INVALID_PARAMETER;
    }
    else
    {
        Pages = (ULONG)ADDRESS_AND_SIZE_TO_SPAN_PAGES(CurrentVa, Length);
    }

    *ScatterGatherListSize = HalpListRequestSize(Pages);
    if (NumberOfMapRegisters)
        *NumberOfMapRegisters = Pages;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
HalpGetDmaTransferInfo(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PMDL Mdl,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteOnly,
    _Inout_ PDMA_TRANSFER_INFO TransferInfo)
{
    ULONG Pages;

    UNREFERENCED_PARAMETER(AdapterObject);
    UNREFERENCED_PARAMETER(WriteOnly);

    /* FIXME: version 0 is refused by the contract, the driver framework leaves the version at 0 */
    if (TransferInfo->Version > DMA_TRANSFER_INFO_VERSION2)
        return STATUS_NOT_SUPPORTED;

    while (Mdl && Offset >= MmGetMdlByteCount(Mdl))
    {
        Offset -= MmGetMdlByteCount(Mdl);
        Mdl = Mdl->Next;
    }

    if (!Mdl)
        return STATUS_INVALID_PARAMETER;

    Pages = HalpCountPages(Mdl, (PUCHAR)MmGetMdlVirtualAddress(Mdl) + Offset, &Length);

    TransferInfo->V1.MapRegisterCount = Pages;
    TransferInfo->V1.ScatterGatherElementCount = Pages;
    TransferInfo->V1.ScatterGatherListSize = HalpListRequestSize(Pages);
    if (TransferInfo->Version == DMA_TRANSFER_INFO_VERSION2)
        TransferInfo->V2.LogicalPageCount = Pages;

    return STATUS_SUCCESS;
}

NTSTATUS
HalpStartListRequest(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PMDL Mdl,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _In_opt_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_opt_ PVOID Context,
    _In_ BOOLEAN WriteToDevice,
    _Out_writes_bytes_opt_(ScatterGatherBufferLength) PVOID ScatterGatherBuffer,
    _In_ ULONG ScatterGatherBufferLength,
    _In_ BOOLEAN MayWait,
    _Out_opt_ PSCATTER_GATHER_LIST *ScatterGatherList)
{
    PDMA_LIST_REQUEST Request = ScatterGatherBuffer;
    PVOID MapRegisterBase = NULL;
    ULONG Size, MapRegisterCount;
    NTSTATUS Status;

    Mdl = HalpFindMdl(Mdl, CurrentVa);
    if (!Mdl || !Length)
        return STATUS_INVALID_PARAMETER;

    Status = HalCalculateScatterGatherListSize(AdapterObject, Mdl, CurrentVa, Length, &Size, &MapRegisterCount);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!ScatterGatherBuffer)
    {
        Request = ExAllocatePoolWithTag(NonPagedPool, Size, TAG_DMA);
        if (!Request)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    else if (ScatterGatherBufferLength < Size)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    Request->Wcb.DeviceObject = DeviceObject;
    Request->Wcb.DeviceContext = Request;
    Request->Wcb.CurrentIrp = DeviceObject->CurrentIrp;
    Request->Wcb.DeviceRoutine = ExecutionRoutine ? HalpBuildListCallback : NULL;
    Request->Wcb.NumberOfMapRegisters = MapRegisterCount;
    Request->AdapterObject = AdapterObject;
    Request->Mdl = Mdl;
    Request->CurrentVa = CurrentVa;
    Request->Length = Length;
    Request->MapRegisterCount = MapRegisterCount;
    Request->MappedMdl = NULL;
    Request->ExecutionRoutine = ExecutionRoutine;
    Request->Context = Context;
    Request->WriteToDevice = WriteToDevice;
    Request->CallerBuffer = ScatterGatherBuffer != NULL;

    if (ScatterGatherList)
        *ScatterGatherList = &Request->List;

    Status = HalpRequestChannel(AdapterObject, &Request->Wcb, MayWait, ExecutionRoutine ? NULL : &MapRegisterBase);
    if (!NT_SUCCESS(Status))
    {
        if (ScatterGatherList)
            *ScatterGatherList = NULL;
        if (!ScatterGatherBuffer)
            ExFreePoolWithTag(Request, TAG_DMA);
        return Status;
    }

    if (!ExecutionRoutine)
        HalpFillList(Request, MapRegisterBase);

    return Status;
}

NTSTATUS
NTAPI
HalBuildScatterGatherList(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PMDL Mdl,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _In_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_opt_ PVOID Context,
    _In_ BOOLEAN WriteToDevice,
    _Out_writes_bytes_opt_(ScatterGatherBufferLength) PVOID ScatterGatherBuffer,
    _In_ ULONG ScatterGatherBufferLength)
{
    return HalpStartListRequest(AdapterObject,
                                DeviceObject,
                                Mdl,
                                CurrentVa,
                                Length,
                                ExecutionRoutine,
                                Context,
                                WriteToDevice,
                                ScatterGatherBuffer,
                                ScatterGatherBufferLength,
                                TRUE,
                                NULL);
}

NTSTATUS
NTAPI
HalGetScatterGatherList(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PMDL Mdl,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _In_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_ PVOID Context,
    _In_ BOOLEAN WriteToDevice)
{
    return HalBuildScatterGatherList(AdapterObject,
                                     DeviceObject,
                                     Mdl,
                                     CurrentVa,
                                     Length,
                                     ExecutionRoutine,
                                     Context,
                                     WriteToDevice,
                                     NULL,
                                     0);
}

VOID
NTAPI
HalPutScatterGatherList(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PSCATTER_GATHER_LIST ScatterGather,
    _In_ BOOLEAN WriteToDevice)
{
    PDMA_LIST_REQUEST Request = (PDMA_LIST_REQUEST)ScatterGather->Reserved;
    PVOID MapRegisterBase = Request->MapRegisterBase;
    PMDL Mdl = Request->Mdl;
    PUCHAR Va = Request->CurrentVa;
    PSCATTER_GATHER_ELEMENT Element;
    ULONG Index;

    UNREFERENCED_PARAMETER(WriteToDevice);

    for (Index = 0; Mdl && Index < ScatterGather->NumberOfElements; Index++)
    {
        Element = &ScatterGather->Elements[Index];
        IoFlushAdapterBuffers(AdapterObject,
                              Mdl,
                              HalpFindMapRegister(Request, MapRegisterBase, Element->Address),
                              Va,
                              Element->Length,
                              Request->WriteToDevice);
        MapRegisterBase = HalpNextMapRegisters(MapRegisterBase, Va, Element->Length);
        HalpAdvancePosition(&Mdl, &Va, Element->Length);
    }

    IoFreeMapRegisters(AdapterObject, Request->MapRegisterBase, Request->MapRegisterCount);
    HalpFreeMappedMdl(Request);

    if (!Request->CallerBuffer)
        ExFreePoolWithTag(Request, TAG_DMA);
}

NTSTATUS
NTAPI
HalpBuildMdlFromScatterGatherList(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PSCATTER_GATHER_LIST ScatterGather,
    _In_ PMDL OriginalMdl,
    _Out_ PMDL *TargetMdl)
{
    PDMA_LIST_REQUEST Request = (PDMA_LIST_REQUEST)ScatterGather->Reserved;
    PSCATTER_GATHER_ELEMENT Element;
    PMDL Mdl, *Link;
    ULONG Index, Page;

    if (!OriginalMdl)
        return STATUS_INVALID_PARAMETER;

    if (!((PADAPTER_OBJECT)DmaAdapter)->NeedsMapRegisters)
    {
        *TargetMdl = OriginalMdl;
        return STATUS_SUCCESS;
    }

    if (Request->MappedMdl)
    {
        *TargetMdl = Request->MappedMdl;
        return STATUS_SUCCESS;
    }

    Link = &Request->MappedMdl;
    for (Index = 0; Index < ScatterGather->NumberOfElements; Index++)
    {
        Element = &ScatterGather->Elements[Index];
        Mdl = IoAllocateMdl(UlongToPtr(BYTE_OFFSET(Element->Address.LowPart)), Element->Length, FALSE, FALSE, NULL);
        if (!Mdl)
        {
            HalpFreeMappedMdl(Request);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        for (Page = 0; Page < ADDRESS_AND_SIZE_TO_SPAN_PAGES(Element->Address.LowPart, Element->Length); Page++)
            MmGetMdlPfnArray(Mdl)[Page] = (PFN_NUMBER)(Element->Address.QuadPart >> PAGE_SHIFT) + Page;
        Mdl->MdlFlags |= MDL_PAGES_LOCKED;
        *Link = Mdl;
        Link = &Mdl->Next;
    }

    *TargetMdl = Request->MappedMdl;
    return STATUS_SUCCESS;
}
