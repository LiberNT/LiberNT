/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DMA transfers through map registers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>

#define SYSTEM_DMA_BOUNDARY_PAGES 0x10
#define BUS_MASTER_BOUNDARY_PAGES 0x100000

static
PROS_MAP_REGISTER_ENTRY
HalpGetRegisters(
    _In_opt_ PVOID MapRegisterBase)
{
    return (PROS_MAP_REGISTER_ENTRY)((ULONG_PTR)MapRegisterBase & ~(ULONG_PTR)MAP_BASE_SW_SG);
}

static
ULONG
HalpGetTransferPiece(
    _In_opt_ PADAPTER_OBJECT AdapterObject,
    _In_ PMDL Mdl,
    _In_opt_ PVOID MapRegisterBase,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _Out_ PPHYSICAL_ADDRESS Address,
    _Out_ PBOOLEAN Bounced)
{
    PFN_NUMBER Boundary = BUS_MASTER_BOUNDARY_PAGES;
    PFN_NUMBER HighestPage = MAXULONG_PTR;
    PPFN_NUMBER Page = MmGetMdlPfnArray(Mdl);
    ULONG Bytes = PAGE_SIZE - BYTE_OFFSET(CurrentVa);
    BOOLEAN Reachable;

    if (MapRegisterBase)
    {
        HighestPage = (PFN_NUMBER)(AdapterObject->HighestAddress >> PAGE_SHIFT);
        if (!AdapterObject->MasterDevice)
            Boundary = SYSTEM_DMA_BOUNDARY_PAGES;
    }

    Page += ((ULONG_PTR)CurrentVa - (ULONG_PTR)Mdl->StartVa) >> PAGE_SHIFT;
    Address->QuadPart = ((LONGLONG)*Page << PAGE_SHIFT) + BYTE_OFFSET(CurrentVa);
    Reachable = *Page <= HighestPage;

    for (; Bytes < Length; Bytes += PAGE_SIZE, Page++)
    {
        if ((Page[1] <= HighestPage) != Reachable)
            break;
        if (Reachable && (Page[1] != Page[0] + 1 || Page[1] % Boundary == 0))
            break;
    }

    *Bounced = !Reachable;
    return min(Bytes, Length);
}

static
VOID
HalpSyncMapBuffers(
    _In_ PMDL Mdl,
    _In_ PROS_MAP_REGISTER_ENTRY Registers,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    PUCHAR Buffer = MmGetSystemAddressForMdlSafe(Mdl, HighPagePriority | MdlMappingNoExecute);
    ULONG Offset = BYTE_OFFSET(CurrentVa);
    PUCHAR MapBuffer;
    ULONG Bytes;

    /* TODO: a buffer that cannot be mapped as a whole has to be copied through a reserved mapping */
    if (!Buffer)
        KeBugCheckEx(HAL_MEMORY_ALLOCATION, PAGE_SIZE, 0, 0, 0);

    Buffer += (ULONG_PTR)CurrentVa - (ULONG_PTR)MmGetMdlVirtualAddress(Mdl);

    for (; Length; Length -= Bytes, Buffer += Bytes, Registers++, Offset = 0)
    {
        Bytes = min(Length, PAGE_SIZE - Offset);
        MapBuffer = (PUCHAR)Registers->VirtualAddress + Offset;
        if (WriteToDevice)
            RtlCopyMemory(MapBuffer, Buffer, Bytes);
        else
            RtlCopyMemory(Buffer, MapBuffer, Bytes);
    }
}

static
VOID
HalpZeroMapBuffers(
    _In_ PROS_MAP_REGISTER_ENTRY Registers,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    ULONG Bytes;

    for (; Length; Length -= Bytes, Registers++, Offset = 0)
    {
        Bytes = min(Length, PAGE_SIZE - Offset);
        RtlZeroMemory((PUCHAR)Registers->VirtualAddress + Offset, Bytes);
    }
}

PHYSICAL_ADDRESS
NTAPI
IoMapTransfer(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID CurrentVa,
    _Inout_ PULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    PROS_MAP_REGISTER_ENTRY Registers = HalpGetRegisters(MapRegisterBase);
    PHYSICAL_ADDRESS Address;
    BOOLEAN Bounced;
    ULONG Bytes;

    if (!MapRegisterBase || !AdapterObject)
    {
        *Length = HalpGetTransferPiece(AdapterObject, Mdl, NULL, CurrentVa, *Length, &Address, &Bounced);
        return Address;
    }

    if (!*Length)
    {
        Address.QuadPart = 0;
        return Address;
    }

    Bytes = HalpGetTransferPiece(AdapterObject, Mdl, MapRegisterBase, CurrentVa, *Length, &Address, &Bounced);
    if ((ULONG_PTR)MapRegisterBase & MAP_BASE_SW_SG)
    {
        Bounced = Bounced || Bytes < *Length;
        Bytes = *Length;
        Registers->Counter = Bounced ? TRANSFER_BOUNCED : 0;
    }
    else
    {
        Registers += Registers->Counter;
        HalpGetRegisters(MapRegisterBase)->Counter += (ULONG)ADDRESS_AND_SIZE_TO_SPAN_PAGES(CurrentVa, Bytes);
    }

    if (Bounced)
    {
        Address.QuadPart = Registers->PhysicalAddress.QuadPart + BYTE_OFFSET(CurrentVa);
        if (WriteToDevice)
            HalpSyncMapBuffers(Mdl, Registers, CurrentVa, Bytes, TRUE);
        else if (!AdapterObject->MasterDevice && AdapterObject->IgnoreCount)
            HalpZeroMapBuffers(Registers, BYTE_OFFSET(CurrentVa), Bytes);
    }

    if (!AdapterObject->MasterDevice)
        HalpStartSystemDma(AdapterObject, Address.LowPart, Bytes, WriteToDevice);

    *Length = Bytes;
    return Address;
}

static
VOID
HalpCopyFromMapRegisters(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _Inout_ PULONG FirstRegister,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length)
{
    PROS_MAP_REGISTER_ENTRY Registers = HalpGetRegisters(MapRegisterBase);
    PHYSICAL_ADDRESS Address;
    BOOLEAN Bounced;
    ULONG Bytes;

    if ((ULONG_PTR)MapRegisterBase & MAP_BASE_SW_SG)
    {
        if (Registers->Counter == TRANSFER_BOUNCED)
            HalpSyncMapBuffers(Mdl, Registers, CurrentVa, Length, FALSE);
        return;
    }

    for (; Length; Length -= Bytes, CurrentVa = (PUCHAR)CurrentVa + Bytes)
    {
        Bytes = HalpGetTransferPiece(AdapterObject, Mdl, MapRegisterBase, CurrentVa, Length, &Address, &Bounced);
        if (Bounced)
            HalpSyncMapBuffers(Mdl, Registers + *FirstRegister, CurrentVa, Bytes, FALSE);
        *FirstRegister += (ULONG)ADDRESS_AND_SIZE_TO_SPAN_PAGES(CurrentVa, Bytes);
    }
}

BOOLEAN
NTAPI
IoFlushAdapterBuffers(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    ULONG FirstRegister = 0;

    if (!Length || !AdapterObject)
        return TRUE;

    if (!AdapterObject->MasterDevice)
        HalpStopSystemDma(AdapterObject);

    if (MapRegisterBase)
    {
        if (!WriteToDevice)
            HalpCopyFromMapRegisters(AdapterObject, Mdl, MapRegisterBase, &FirstRegister, CurrentVa, Length);
        HalpGetRegisters(MapRegisterBase)->Counter = 0;
    }

    return TRUE;
}

PMDL
HalpFindTransferMdl(
    _In_opt_ PMDL Mdl,
    _Inout_ PULONGLONG Offset)
{
    while (Mdl && *Offset >= MmGetMdlByteCount(Mdl))
    {
        *Offset -= MmGetMdlByteCount(Mdl);
        Mdl = Mdl->Next;
    }

    return Mdl;
}

static
NTSTATUS
NTAPI
HalpMapTransferEx(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _In_ ULONGLONG Offset,
    _In_ ULONG DeviceOffset,
    _Inout_ PULONG Length,
    _In_ BOOLEAN WriteToDevice,
    _Out_writes_bytes_opt_(ScatterGatherBufferLength) PSCATTER_GATHER_LIST ScatterGatherBuffer,
    _In_ ULONG ScatterGatherBufferLength,
    _In_opt_ PDMA_COMPLETION_ROUTINE DmaCompletionRoutine,
    _In_opt_ PVOID CompletionContext)
{
    PADAPTER_OBJECT AdapterObject = (PADAPTER_OBJECT)DmaAdapter;
    ULONG MaximumElements = 1, Elements = 0, Mapped = 0, Bytes;
    PSCATTER_GATHER_ELEMENT Element;
    PHYSICAL_ADDRESS Address;

    UNREFERENCED_PARAMETER(DeviceOffset);
    UNREFERENCED_PARAMETER(CompletionContext);

    /* TODO: a system DMA transfer does not call a completion routine */
    if (DmaCompletionRoutine)
        return STATUS_NOT_SUPPORTED;

    if (ScatterGatherBuffer ? ScatterGatherBufferLength < FIELD_OFFSET(SCATTER_GATHER_LIST, Elements[1])
                            : AdapterObject->MasterDevice)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Mdl = HalpFindTransferMdl(Mdl, &Offset);
    if (!Mdl)
        return STATUS_INVALID_PARAMETER;

    if (AdapterObject->MasterDevice && AdapterObject->ScatterGather)
    {
        MaximumElements = (ScatterGatherBufferLength - FIELD_OFFSET(SCATTER_GATHER_LIST, Elements)) /
                          sizeof(SCATTER_GATHER_ELEMENT);
    }

    while (Mdl && Mapped < *Length && Elements < MaximumElements)
    {
        Bytes = min(*Length - Mapped, MmGetMdlByteCount(Mdl) - (ULONG)Offset);
        Address = IoMapTransfer(AdapterObject,
                                Mdl,
                                MapRegisterBase,
                                (PUCHAR)MmGetMdlVirtualAddress(Mdl) + Offset,
                                &Bytes,
                                WriteToDevice);
        if (ScatterGatherBuffer)
        {
            Element = &ScatterGatherBuffer->Elements[Elements];
            Element->Address = Address;
            Element->Length = Bytes;
            Element->Reserved = 0;
        }

        Elements++;
        Mapped += Bytes;
        Offset += Bytes;
        Mdl = HalpFindTransferMdl(Mdl, &Offset);
    }

    if (ScatterGatherBuffer)
    {
        ScatterGatherBuffer->NumberOfElements = Elements;
        ScatterGatherBuffer->Reserved = 0;
    }

    *Length = Mapped;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
HalpFlushAdapterBuffersEx(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    PADAPTER_OBJECT AdapterObject = (PADAPTER_OBJECT)DmaAdapter;
    ULONG FirstRegister = 0, Bytes;

    if (!Length)
        return STATUS_SUCCESS;

    Mdl = HalpFindTransferMdl(Mdl, &Offset);
    if (!Mdl)
        return STATUS_INVALID_PARAMETER;

    if (!AdapterObject->MasterDevice)
        HalpStopSystemDma(AdapterObject);
    if (!AdapterObject->NeedsMapRegisters)
        return STATUS_SUCCESS;
    if (!MapRegisterBase)
        return STATUS_UNSUCCESSFUL;

    while (!WriteToDevice && Mdl && Length)
    {
        Bytes = min(Length, MmGetMdlByteCount(Mdl) - (ULONG)Offset);
        HalpCopyFromMapRegisters(AdapterObject,
                                 Mdl,
                                 MapRegisterBase,
                                 &FirstRegister,
                                 (PUCHAR)MmGetMdlVirtualAddress(Mdl) + Offset,
                                 Bytes);

        Length = AdapterObject->ScatterGather ? Length - Bytes : 0;
        Offset += Bytes;
        Mdl = HalpFindTransferMdl(Mdl, &Offset);
    }

    HalpGetRegisters(MapRegisterBase)->Counter = 0;
    return STATUS_SUCCESS;
}

CODE_SEG("INIT")
VOID
HalpAddTransferOperations(
    _Inout_ PDMA_OPERATIONS Operations)
{
    Operations->MapTransfer = (PMAP_TRANSFER)IoMapTransfer;
    Operations->FlushAdapterBuffers = (PFLUSH_ADAPTER_BUFFERS)IoFlushAdapterBuffers;
    Operations->MapTransferEx = HalpMapTransferEx;
    Operations->FlushAdapterBuffersEx = HalpFlushAdapterBuffersEx;
}
