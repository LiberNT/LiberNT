/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network configuration, change notifications and IP helper requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Original file: drivers/network/tcpip/tcpip/main.c
 * COPYRIGHT:   See COPYING in the top level directory
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 */

#include "precomp.h"
#include <dispatch.h>
#include <psdk/ipexport.h>
#include <icmp_undoc.h>
#include "socket_options.h"
#include <lwip/tcpip.h>
#include "mptcp_tcp.h"

static LIST_ENTRY TiChangeIrps;
static KSPIN_LOCK TiChangeLock;
static ULONG TiChangeGeneration;

static
VOID
NTAPI
TiChangeCancel(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp)
{
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    KeAcquireSpinLock(&TiChangeLock, &OldIrql);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&TiChangeLock, OldIrql);
    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
NTSTATUS
TiWaitChange(
    PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    PULONG Generation = Irp->AssociatedIrp.SystemBuffer;
    KIRQL OldIrql;

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(ULONG) ||
        IrpSp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(ULONG))
        return STATUS_INVALID_PARAMETER;

    KeAcquireSpinLock(&TiChangeLock, &OldIrql);
    if (*Generation != TiChangeGeneration)
    {
        *Generation = TiChangeGeneration;
        KeReleaseSpinLock(&TiChangeLock, OldIrql);
        Irp->IoStatus.Information = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    IoSetCancelRoutine(Irp, TiChangeCancel);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
    {
        KeReleaseSpinLock(&TiChangeLock, OldIrql);
        return STATUS_CANCELLED;
    }
    IoMarkIrpPending(Irp);
    InsertTailList(&TiChangeIrps, &Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&TiChangeLock, OldIrql);
    return STATUS_PENDING;
}

VOID
TiSignalChange(VOID)
{
    LIST_ENTRY Completed;
    PLIST_ENTRY Entry, Next;
    KIRQL OldIrql;

    InitializeListHead(&Completed);
    KeAcquireSpinLock(&TiChangeLock, &OldIrql);
    TiChangeGeneration++;
    for (Entry = TiChangeIrps.Flink; Entry != &TiChangeIrps; Entry = Next)
    {
        PIRP Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);

        Next = Entry->Flink;
        if (!IoSetCancelRoutine(Irp, NULL))
            continue;
        RemoveEntryList(Entry);
        *(PULONG)Irp->AssociatedIrp.SystemBuffer = TiChangeGeneration;
        InsertTailList(&Completed, Entry);
    }
    KeReleaseSpinLock(&TiChangeLock, OldIrql);

    while (!IsListEmpty(&Completed))
    {
        PIRP Irp = CONTAINING_RECORD(RemoveHeadList(&Completed), IRP, Tail.Overlay.ListEntry);

        Irp->IoStatus.Status = STATUS_SUCCESS;
        Irp->IoStatus.Information = sizeof(ULONG);
        IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    }
}

VOID
InetInitializeControl(VOID)
{
    InitializeListHead(&TiChangeIrps);
    KeInitializeSpinLock(&TiChangeLock);
}

NTSTATUS NTAPI
InetControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    ULONG Code = IrpSp->Parameters.DeviceIoControl.IoControlCode;
    NTSTATUS Status = STATUS_INVALID_DEVICE_REQUEST;

    Irp->IoStatus.Information = 0;
    if (!IrpSp->FileObject || !IrpSp->FileObject->FsContext)
        return IRPFinish(Irp, STATUS_INVALID_HANDLE);
    if (Irp->RequestorMode == UserMode &&
        (ULONG_PTR)IrpSp->FileObject->FsContext2 != TDI_CONTROL_CHANNEL_FILE &&
        IrpSp->Parameters.DeviceIoControl.IoControlCode != IOCTL_TCP_QUERY_INFORMATION_EX &&
        Code != IOCTL_LIBERNT_TCP_IS_MPTCP &&
        IrpSp->Parameters.DeviceIoControl.IoControlCode != IOCTL_TCP_SET_INFORMATION_EX)
    {
        return IRPFinish(Irp, STATUS_ACCESS_DENIED);
    }

    switch (Code)
    {
        case IOCTL_LIBERNT_MPTCP_MANAGE:
            if (Irp->RequestorMode != KernelMode)
                return IRPFinish(Irp, STATUS_ACCESS_DENIED);
            if (DeviceObject != TCPDeviceObject || IrpSp->Parameters.DeviceIoControl.InputBufferLength != sizeof(MP_COMMAND) ||
                KeGetCurrentIrql() != PASSIVE_LEVEL)
                return IRPFinish(Irp, STATUS_INVALID_PARAMETER);
            LOCK_TCPIP_CORE();
            Status = MpTcpManage(Irp->AssociatedIrp.SystemBuffer) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
            UNLOCK_TCPIP_CORE();
            break;
        case IOCTL_LIBERNT_MPTCP_LIMITS:
            if (Irp->RequestorMode != KernelMode)
                return IRPFinish(Irp, STATUS_ACCESS_DENIED);
            if (DeviceObject == TCPDeviceObject && PtrToUlong(IrpSp->FileObject->FsContext2) == TDI_TRANSPORT_ADDRESS_FILE)
            {
                PTRANSPORT_CONTEXT Transport = IrpSp->FileObject->FsContext;
                PADDRESS_FILE File = Transport->Handle.AddressHandle;
                const MP_POLICY_BINDING *Binding = Irp->AssociatedIrp.SystemBuffer;
                MP_POLICY *Policy;

                if (IrpSp->Parameters.DeviceIoControl.InputBufferLength != sizeof(*Binding) || !Binding->Policy)
                    return IRPFinish(Irp, STATUS_INVALID_PARAMETER);
                Policy = Binding->Policy;
                ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
                LockObject(File);
                if (File->MptcpPolicy == Policy && File->MptcpJoinOnly == !!Binding->JoinOnly &&
                    File->MptcpUserspace == !!Binding->Userspace)
                    Status = STATUS_SUCCESS;
                else if (File->Listener || File->Connection || File->MptcpPolicy)
                    Status = STATUS_INVALID_DEVICE_STATE;
                else
                {
                    MpPolicyReference(Policy);
                    File->MptcpPolicy = Policy;
                    File->MptcpJoinOnly = !!Binding->JoinOnly;
                    File->MptcpUserspace = !!Binding->Userspace;
                    Status = STATUS_SUCCESS;
                }
                UnlockObject(File);
            }
            break;
        case IOCTL_LIBERNT_MPTCP_QUERY:
            if (Irp->RequestorMode != KernelMode)
                return IRPFinish(Irp, STATUS_ACCESS_DENIED);
            /* Fall through for the common connection lifetime and lock order. */
        case IOCTL_LIBERNT_TCP_IS_MPTCP:
            if (DeviceObject == TCPDeviceObject && PtrToUlong(IrpSp->FileObject->FsContext2) == TDI_CONNECTION_FILE)
            {
                PTRANSPORT_CONTEXT Transport = IrpSp->FileObject->FsContext;
                PCONNECTION_ENDPOINT Connection = Transport->Handle.ConnectionContext;

                ULONG Size = Code == IOCTL_LIBERNT_MPTCP_QUERY ? sizeof(MP_SOCKET_INFO) : sizeof(ULONG);

                if (IrpSp->Parameters.DeviceIoControl.OutputBufferLength < Size)
                    return IRPFinish(Irp, STATUS_BUFFER_TOO_SMALL);
                ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
                LOCK_TCPIP_CORE();
                LockObject(Connection);
                if (Code == IOCTL_LIBERNT_MPTCP_QUERY)
                    MpTcpSnapshot(Connection->SocketContext, Irp->AssociatedIrp.SystemBuffer);
                else
                    *(PULONG)Irp->AssociatedIrp.SystemBuffer = MpTcpEstablished(Connection->SocketContext);
                UnlockObject(Connection);
                UNLOCK_TCPIP_CORE();
                Irp->IoStatus.Information = Size;
                Status = STATUS_SUCCESS;
            }
            break;
        case IOCTL_TCP_QUERY_INFORMATION_EX:
            Status = DispTdiQueryInformationEx(Irp, IrpSp);
            break;
        case IOCTL_TCP_SET_INFORMATION_EX:
            Status = DispTdiSetInformationEx(Irp, IrpSp);
            break;
        case IOCTL_SET_IP_ADDRESS:
            Status = DispTdiSetIPAddress(Irp, IrpSp);
            break;
        case IOCTL_DELETE_IP_ADDRESS:
            Status = DispTdiDeleteIPAddress(Irp, IrpSp);
            break;
        case IOCTL_IP_GET_BEST_SOURCE:
            Status = DispTdiGetBestSource(Irp, IrpSp);
            break;
        case IOCTL_IP_RESOLVE_NEIGHBOR:
        case IOCTL_QUERY_IP_HW_ADDRESS:
            Status = DispTdiQueryIpHwAddress(DeviceObject, Irp, IrpSp);
            break;
        case IOCTL_ICMP_ECHO_REQUEST:
        case IOCTL_ICMP_ECHO_REQUEST_FROM:
            if (DeviceObject != IP6DeviceObject)
                Status = DispEchoRequest(DeviceObject, Irp, IrpSp);
            break;
        case IOCTL_ICMPV6_ECHO_REQUEST:
            if (DeviceObject == IP6DeviceObject)
                Status = LibICMP6EchoRequest(DeviceObject, Irp, IrpSp);
            else
                Status = STATUS_INVALID_DEVICE_REQUEST;
            break;

        case IOCTL_IP_INTERFACE_INFO:
            Status = STATUS_INVALID_PARAMETER;
            break;

        case IOCTL_IP6_SET_ADDRESS:
            if (DeviceObject != IP6DeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP6_ADDRESS_SET))
                Status = STATUS_INVALID_PARAMETER;
            else
                Status = LibIP6SetAddress(Irp->AssociatedIrp.SystemBuffer);
            break;

        case IOCTL_IP6_SET_ROUTE:
            if (DeviceObject != IP6DeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP6_ROUTE_SET))
                Status = STATUS_INVALID_PARAMETER;
            else
                Status = LibIP6SetRoute(Irp->AssociatedIrp.SystemBuffer);
            break;

        case IOCTL_IP6_SET_INTERFACE:
            if (DeviceObject != IP6DeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP6_INTERFACE_SET))
                Status = STATUS_INVALID_PARAMETER;
            else
                Status = LibIP6SetInterface(Irp->AssociatedIrp.SystemBuffer);
            break;

        case IOCTL_IP6_SET_NEIGHBOR:
            if (DeviceObject != IP6DeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP6_NEIGHBOR_SET))
                Status = STATUS_INVALID_PARAMETER;
            else
                Status = LibIP6SetNeighbor(Irp->AssociatedIrp.SystemBuffer);
            break;

        case IOCTL_IP_QUERY_INTERFACE:
        case IOCTL_IP_SET_INTERFACE:
            if (DeviceObject != IPDeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP4_INTERFACE_INFO) ||
                     (IrpSp->Parameters.DeviceIoControl.IoControlCode == IOCTL_IP_QUERY_INTERFACE &&
                      IrpSp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(IP4_INTERFACE_INFO)))
                Status = STATUS_INVALID_PARAMETER;
            else if (IrpSp->Parameters.DeviceIoControl.IoControlCode == IOCTL_IP_SET_INTERFACE)
                Status = IPSetInterfaceV4(Irp->AssociatedIrp.SystemBuffer);
            else
            {
                ULONG Length = IrpSp->Parameters.DeviceIoControl.OutputBufferLength;
                ULONG Size = Length >= sizeof(IP4_INTERFACE_STATISTICS) ? sizeof(IP4_INTERFACE_STATISTICS) :
                             Length >= sizeof(IP4_INTERFACE_INFO_EX) ? sizeof(IP4_INTERFACE_INFO_EX) : sizeof(IP4_INTERFACE_INFO);

                ASSERT(Irp->AssociatedIrp.SystemBuffer != NULL);
                Status = IPQueryInterfaceV4(Irp->AssociatedIrp.SystemBuffer, Size);
                if (NT_SUCCESS(Status))
                    Irp->IoStatus.Information = Size;
            }
            break;

        case IOCTL_IP_WAIT_CHANGE:
            if (DeviceObject != IPDeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else
                Status = TiWaitChange(Irp, IrpSp);
            break;

        case IOCTL_IP_CHANGE_MEMBERSHIP:
            if (DeviceObject != IPDeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP_MEMBERSHIP_REQUEST))
                Status = STATUS_INVALID_PARAMETER;
            else
                Status = InetChangeMembership(IrpSp->FileObject, Irp->AssociatedIrp.SystemBuffer);
            break;

        case IOCTL_IP_QUERY_PATHS:
            if (DeviceObject == IPDeviceObject)
                Status = PathQuery(Irp->AssociatedIrp.SystemBuffer,
                                   IrpSp->Parameters.DeviceIoControl.OutputBufferLength,
                                   (PULONG)&Irp->IoStatus.Information);
            else if (DeviceObject == IP6DeviceObject)
                Status = LibIP6QueryPaths(Irp->AssociatedIrp.SystemBuffer,
                                          IrpSp->Parameters.DeviceIoControl.OutputBufferLength,
                                          (PULONG)&Irp->IoStatus.Information);
            else
                Status = STATUS_INVALID_DEVICE_REQUEST;
            break;

        case IOCTL_IP_FLUSH_PATHS:
            if (DeviceObject == IPDeviceObject)
            {
                PathFlush();
                Status = STATUS_SUCCESS;
            }
            else if (DeviceObject == IP6DeviceObject)
                Status = LibIP6FlushPaths();
            else
                Status = STATUS_INVALID_DEVICE_REQUEST;
            break;

        case IOCTL_IP_QUERY_ROUTE:
            if (DeviceObject != IPDeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP4_ROUTE_INFO) ||
                     IrpSp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(IP4_ROUTE_INFO))
                Status = STATUS_INVALID_PARAMETER;
            else
            {
                Status = RouterQueryRouteV4(Irp->AssociatedIrp.SystemBuffer);
                if (NT_SUCCESS(Status))
                    Irp->IoStatus.Information = sizeof(IP4_ROUTE_INFO);
            }
            break;

        case IOCTL_IP_SET_ROUTE:
            if (DeviceObject != IPDeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP4_ROUTE_INFO))
                Status = STATUS_INVALID_PARAMETER;
            else
                Status = RouterSetRouteV4(Irp->AssociatedIrp.SystemBuffer);
            break;

        case IOCTL_IP_SET_ADDRESS:
            if (DeviceObject != IPDeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP4_ADDRESS_INFO) ||
                     IrpSp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(IP4_ADDRESS_INFO))
                Status = STATUS_INVALID_PARAMETER;
            else
            {
                Status = IPSetAddressV4(Irp->AssociatedIrp.SystemBuffer);
                if (NT_SUCCESS(Status))
                    Irp->IoStatus.Information = sizeof(IP4_ADDRESS_INFO);
            }
            break;

        case IOCTL_IP_QUERY_ADDRESS:
            if (DeviceObject != IPDeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP4_ADDRESS_INFO) ||
                     IrpSp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(IP4_ADDRESS_INFO))
                Status = STATUS_INVALID_PARAMETER;
            else
            {
                Status = IPQueryAddressV4(Irp->AssociatedIrp.SystemBuffer);
                if (NT_SUCCESS(Status))
                    Irp->IoStatus.Information = sizeof(IP4_ADDRESS_INFO);
            }
            break;

        case IOCTL_IP6_GET_BEST_ROUTE:
            if (DeviceObject != IP6DeviceObject)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP6_BEST_ROUTE) ||
                     IrpSp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(IP6_BEST_ROUTE))
                Status = STATUS_INVALID_PARAMETER;
            else
            {
                Status = LibIP6GetBestRoute(Irp->AssociatedIrp.SystemBuffer);
                if (NT_SUCCESS(Status))
                    Irp->IoStatus.Information = sizeof(IP6_BEST_ROUTE);
            }
            break;

        case IOCTL_IP6_QUERY_TABLE:
        {
            ULONG TableId;

            if (DeviceObject != IP6DeviceObject)
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            }
            if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(ULONG))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            TableId = *(PULONG)Irp->AssociatedIrp.SystemBuffer;
            Status = InfoIp6QueryTable(TableId,
                                       Irp->AssociatedIrp.SystemBuffer,
                                       IrpSp->Parameters.DeviceIoControl.OutputBufferLength,
                                       (PULONG)&Irp->IoStatus.Information);
            break;
        }

        default:
            break;
    }
    if (Status == STATUS_PENDING)
        return Status;
    if (NT_SUCCESS(Status))
    {
        switch (Code)
        {
            case IOCTL_SET_IP_ADDRESS:
            case IOCTL_DELETE_IP_ADDRESS:
            case IOCTL_IP6_SET_ADDRESS:
            case IOCTL_IP6_SET_ROUTE:
            case IOCTL_IP6_SET_INTERFACE:
            case IOCTL_IP6_SET_NEIGHBOR:
            case IOCTL_IP_SET_INTERFACE:
                TiSignalChange();
                break;
        }
    }
    return IRPFinish(Irp, Status);
}
