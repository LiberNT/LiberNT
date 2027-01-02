/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Capture transport control requests and apply IPv4 configuration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <libernt/drivers/tcplisten.h>
#include <dispatch.h>
#include <tcpip_undoc.h>

static NTSTATUS
CaptureQuery(PIRP Irp, PIO_STACK_LOCATION Stack, PTCP_REQUEST_QUERY_INFORMATION_EX Query)
{
    ULONG Size = Stack->Parameters.DeviceIoControl.InputBufferLength;
    PUCHAR Input = Stack->Parameters.DeviceIoControl.Type3InputBuffer;
    ULONG Offset = FIELD_OFFSET(TCP_REQUEST_QUERY_INFORMATION_EX, Context);

    if (sizeof(ULONG_PTR) > sizeof(ULONG) && IoIs32bitProcess(Irp))
        Offset = ALIGN_UP_BY(sizeof(Query->ID), sizeof(ULONG));
    if (!Input || Size < Offset + sizeof(Query->Context))
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead(Input, Offset + sizeof(Query->Context), 1);
        RtlCopyMemory(&Query->ID, Input, sizeof(Query->ID));
        RtlCopyMemory(Query->Context, Input + Offset, sizeof(Query->Context));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    return STATUS_SUCCESS;
}

NTSTATUS
DispTdiQueryInformationEx(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    TCP_REQUEST_QUERY_INFORMATION_EX Query;
    TDI_REQUEST Request = {0};
    PTRANSPORT_CONTEXT Transport = Stack->FileObject->FsContext;
    ULONG Capacity = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    UINT Length = Capacity;
    PMDL Mdl = NULL;
    PVOID Output = NULL;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    Status = CaptureQuery(Irp, Stack, &Query);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Query.ID.toi_type == INFO_TYPE_ADDRESS_OBJECT)
    {
        if (PtrToUlong(Stack->FileObject->FsContext2) != TDI_TRANSPORT_ADDRESS_FILE)
            return STATUS_INVALID_HANDLE;
        Request.Handle.AddressHandle = Transport->Handle.AddressHandle;
    }
    if (Capacity)
    {
        if (!Irp->UserBuffer || Capacity > MAXLONG)
            return STATUS_INVALID_USER_BUFFER;
        Output = ExAllocatePoolZero(NonPagedPool, Capacity, QUERY_CONTEXT_TAG);
        if (!Output)
            return STATUS_INSUFFICIENT_RESOURCES;
        Mdl = IoAllocateMdl(Output, Capacity, FALSE, FALSE, NULL);
        if (!Mdl)
        {
            ExFreePoolWithTag(Output, QUERY_CONTEXT_TAG);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        MmBuildMdlForNonPagedPool(Mdl);
    }
    Status = InfoTdiQueryInformationEx(&Request, &Query.ID, Mdl, &Length, Query.Context);
    if (NT_SUCCESS(Status) && Length && Capacity)
    {
        if (Length > Capacity)
            Status = STATUS_BUFFER_OVERFLOW;
        else
        {
            _SEH2_TRY
            {
                if (Irp->RequestorMode != KernelMode)
                    ProbeForWrite(Irp->UserBuffer, Length, 1);
                RtlCopyMemory(Irp->UserBuffer, Output, Length);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
    }
    if (Mdl)
        IoFreeMdl(Mdl);
    if (Output)
        ExFreePoolWithTag(Output, QUERY_CONTEXT_TAG);
    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW || Status == STATUS_BUFFER_TOO_SMALL)
        Irp->IoStatus.Information = Length;
    return Status;
}

NTSTATUS
DispTdiSetInformationEx(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    PTCP_REQUEST_SET_INFORMATION_EX Input = Irp->AssociatedIrp.SystemBuffer;
    ULONG Size = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG Header = FIELD_OFFSET(TCP_REQUEST_SET_INFORMATION_EX, Buffer);
    PTRANSPORT_CONTEXT Transport = Stack->FileObject->FsContext;
    ULONG Kind = PtrToUlong(Stack->FileObject->FsContext2);
    TDI_REQUEST Request = {0};

    if (!Input || Size < Header || Input->BufferSize > Size - Header)
        return STATUS_INVALID_PARAMETER;
    if (Irp->RequestorMode != KernelMode && Input->ID.toi_class == INFO_CLASS_PROTOCOL &&
        Input->ID.toi_id == AO_OPTION_TCP_START_LISTENER &&
        (Input->ID.toi_type == INFO_TYPE_ADDRESS_OBJECT || Input->ID.toi_type == INFO_TYPE_CONNECTION))
        return STATUS_ACCESS_DENIED;
    if (Input->ID.toi_type == INFO_TYPE_CONNECTION && Kind == TDI_CONNECTION_FILE)
        return SetConnectionEndpointInfo(&Input->ID, Transport->Handle.ConnectionContext, Input->Buffer, Input->BufferSize);
    if (Input->ID.toi_type == INFO_TYPE_CONNECTION || Input->ID.toi_type == INFO_TYPE_ADDRESS_OBJECT)
    {
        if (Kind != TDI_TRANSPORT_ADDRESS_FILE)
            return STATUS_INVALID_HANDLE;
        Request.Handle.AddressHandle = Transport->Handle.AddressHandle;
    }
    return InfoTdiSetInformationEx(&Request, &Input->ID, Input->Buffer, Input->BufferSize);
}

NTSTATUS
DispTdiSetIPAddress(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    PIP_SET_ADDRESS Data = Irp->AssociatedIrp.SystemBuffer;
    PIP_INTERFACE Interface;
    ULONG Context, Instance;
    NTSTATUS Status;

    if (!Data || Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Data) ||
        Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Data))
        return STATUS_BUFFER_TOO_SMALL;
    Interface = Data->NteIndex ? IPLocateInterfaceByIndex(Data->NteIndex) : GetDefaultInterface();
    if (!Interface)
        return STATUS_INVALID_PARAMETER;
    Status = IPAddInterfaceAddress(Interface, Data->Address, Data->Netmask, &Context, &Instance);
    IPDereferenceInterface(Interface);
    if (NT_SUCCESS(Status))
    {
        Data->NteIndex = Context;
        Data->Address = Instance;
        Irp->IoStatus.Information = sizeof(*Data);
    }
    return Status;
}

NTSTATUS
DispTdiDeleteIPAddress(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    if (!Irp->AssociatedIrp.SystemBuffer || Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(ULONG))
        return STATUS_BUFFER_TOO_SMALL;
    return IPDeleteInterfaceAddress(*(PULONG)Irp->AssociatedIrp.SystemBuffer);
}

NTSTATUS
DispTdiGetBestSource(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    PIP_BEST_SOURCE Data = Irp->AssociatedIrp.SystemBuffer;
    IP_ADDRESS Destination, Local;
    PIP_INTERFACE Interface;
    PNEIGHBOR_CACHE_ENTRY Hop;
    NTSTATUS Status = STATUS_NETWORK_UNREACHABLE;

    if (!Data || Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Data) ||
        Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Data))
        return STATUS_BUFFER_TOO_SMALL;
    AddrInitIPv4(&Destination, Data->Destination);
    if (Data->InterfaceIndex)
    {
        Interface = IPLocateInterfaceByIndex(Data->InterfaceIndex);
        if (!Interface)
            return STATUS_INVALID_PARAMETER;
        Hop = RouteGetRouteOnInterface(&Destination, Interface);
        IPDereferenceInterface(Interface);
    }
    else
        Hop = RouteGetRouteToDestination(&Destination);
    if (!Hop)
        return STATUS_NETWORK_UNREACHABLE;
    if (GetInterfaceSourceAddress(Hop->Interface, &Destination, &Hop->Address, &Local))
    {
        Data->InterfaceIndex = Hop->Interface->Index;
        Data->Source = Local.Address.IPv4Address;
        Data->NextHop = Hop->Address.Address.IPv4Address;
        Irp->IoStatus.Information = sizeof(*Data);
        Status = STATUS_SUCCESS;
    }
    NBDereferenceNeighbor(Hop);
    return Status;
}

NTSTATUS
DispTdiQueryIpHwAddress(PDEVICE_OBJECT Device, PIRP Irp, PIO_STACK_LOCATION Stack)
{
    ULONG *Input = Irp->AssociatedIrp.SystemBuffer;
    IP_ADDRESS Destination, Source;
    PNEIGHBOR_CACHE_ENTRY Hop;
    PIP_INTERFACE Interface;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Device);
    if (!Input || Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(ULONG))
        return STATUS_INVALID_PARAMETER;
    AddrInitIPv4(&Destination, Input[0]);
    AddrInitIPv4(&Source, Stack->Parameters.DeviceIoControl.InputBufferLength >= 2 * sizeof(ULONG) ? Input[1] : 0);
    Interface = AddrLocateInterface(&Destination);
    if (Interface)
    {
        ULONG Size = Interface->AddressLength;

        Status = STATUS_BUFFER_TOO_SMALL;
        if (Stack->Parameters.DeviceIoControl.OutputBufferLength >= Size)
        {
            if (Size)
                RtlCopyMemory(Input, Interface->Address, Size);
            Irp->IoStatus.Information = Size;
            Status = STATUS_SUCCESS;
        }
        IPDereferenceInterface(Interface);
        return Status;
    }
    if (AddrIsUnspecified(&Source))
        Hop = RouteGetRouteToDestination(&Destination);
    else
    {
        Interface = AddrLocateInterface(&Source);
        if (!Interface)
            return STATUS_INVALID_ADDRESS;
        Hop = RouteGetRouteOnInterface(&Destination, Interface);
        IPDereferenceInterface(Interface);
    }
    if (!Hop)
        return STATUS_NETWORK_UNREACHABLE;
    Status = NBResolveAddress(Hop, Irp);
    NBDereferenceNeighbor(Hop);
    return Status;
}
