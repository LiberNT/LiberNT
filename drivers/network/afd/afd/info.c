/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             drivers/net/afd/afd/info.c
 * PURPOSE:          Ancillary functions driver
 * PROGRAMMER:       Art Yerkes (ayerkes@speakeasy.net)
 * UPDATE HISTORY:
 * 20040708 Created
 */

#include "afd.h"
#include <tdiinfo.h>

NTSTATUS
AfdApplyDatagramReceiveWindow(PAFD_FCB FCB)
{
    static const UNICODE_STRING Udp = RTL_CONSTANT_STRING(L"\\Device\\Udp");
    static const UNICODE_STRING Udp6 = RTL_CONSTANT_STRING(L"\\Device\\Udp6");
    NTSTATUS Status;

    if (!FCB->AddressFile.Object ||
        (!RtlEqualUnicodeString(&FCB->TdiDeviceName, &Udp, TRUE) &&
         !RtlEqualUnicodeString(&FCB->TdiDeviceName, &Udp6, TRUE)))
        return STATUS_SUCCESS;
    Status = TdiSetInformationEx(FCB->AddressFile.Object, CL_TL_ENTITY, 0, INFO_CLASS_PROTOCOL,
                                 INFO_TYPE_ADDRESS_OBJECT, AO_OPTION_UDP_RECEIVE_WINDOW,
                                 &FCB->Recv.Size, sizeof(FCB->Recv.Size));
    if (Status == STATUS_INVALID_PARAMETER || Status == STATUS_INVALID_DEVICE_REQUEST ||
        Status == STATUS_NOT_IMPLEMENTED || Status == STATUS_NOT_SUPPORTED)
        return STATUS_SUCCESS;
    return Status;
}

BOOLEAN
AfdTryApplyPendingReceiveWindow(PAFD_FCB FCB)
{
    UINT BytesAvailable;

    if (!FCB->PendingReceiveWindowSize)
        return TRUE;

    ASSERT(!FCB->ReceiveIrp.InFlightRequest);

    if (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
    {
        FCB->Recv.Size = FCB->PendingReceiveWindowSize;
        FCB->PendingReceiveWindowSize = 0;
        return TRUE;
    }

    BytesAvailable = FCB->Recv.Content - FCB->Recv.BytesUsed;
    if (BytesAvailable > FCB->PendingReceiveWindowSize)
        return FALSE;

    if (BytesAvailable && FCB->Recv.BytesUsed)
    {
        RtlMoveMemory(FCB->Recv.Window,
                      FCB->Recv.Window + FCB->Recv.BytesUsed,
                      BytesAvailable);
    }

    FCB->Recv.Size = FCB->PendingReceiveWindowSize;
    FCB->Recv.Content = BytesAvailable;
    FCB->Recv.BytesUsed = 0;
    FCB->PendingReceiveWindowSize = 0;

    return TRUE;
}

NTSTATUS NTAPI
AfdGetInfo( PDEVICE_OBJECT DeviceObject, PIRP Irp,
            PIO_STACK_LOCATION IrpSp ) {
    NTSTATUS Status = STATUS_SUCCESS;
    PAFD_INFO InfoReq = LockRequest(Irp, IrpSp, TRUE, NULL);
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;
    PLIST_ENTRY CurrentEntry;

    UNREFERENCED_PARAMETER(DeviceObject);

    AFD_DbgPrint(MID_TRACE,("Called %p %x\n", InfoReq,
                            InfoReq ? InfoReq->InformationClass : 0));

    if( !SocketAcquireStateLock( FCB ) ) return LostSocket( Irp );

    if (!InfoReq)
        return UnlockAndMaybeComplete(FCB, STATUS_NO_MEMORY, Irp, 0);

    _SEH2_TRY {
        switch( InfoReq->InformationClass ) {
        case AFD_INFO_RECEIVE_WINDOW_SIZE:
            InfoReq->Information.Ulong = FCB->ReportedReceiveWindowSize;
            break;

        case AFD_INFO_SEND_WINDOW_SIZE:
            InfoReq->Information.Ulong = FCB->Send.Size;
            AFD_DbgPrint(MID_TRACE,("Send window size %u\n", FCB->Send.Size));
            break;

        case AFD_INFO_GROUP_ID_TYPE:
            InfoReq->Information.LargeInteger.u.HighPart = FCB->GroupType;
            InfoReq->Information.LargeInteger.u.LowPart = FCB->GroupID;
            AFD_DbgPrint(MID_TRACE, ("Group ID: %u Group Type: %u\n", FCB->GroupID, FCB->GroupType));
            break;

        case AFD_INFO_BLOCKING_MODE:
            InfoReq->Information.Boolean = FCB->NonBlocking;
            break;

    case AFD_INFO_INLINING_MODE:
        InfoReq->Information.Boolean = FCB->OobInline;
        break;

    case AFD_INFO_RECEIVE_CONTENT_SIZE:
        InfoReq->Information.Ulong = FCB->Recv.Content - FCB->Recv.BytesUsed;
        break;

        case AFD_INFO_SENDS_IN_PROGRESS:
            InfoReq->Information.Ulong = 0;

            /* Count the queued sends */
            CurrentEntry = FCB->PendingIrpList[FUNCTION_SEND].Flink;
            while (CurrentEntry != &FCB->PendingIrpList[FUNCTION_SEND])
            {
                 InfoReq->Information.Ulong++;
                 CurrentEntry = CurrentEntry->Flink;
            }

        /* This needs to count too because when this is dispatched
         * the user-mode IRP has already been completed and therefore
         * will NOT be in our pending IRP list. We count this as one send
         * outstanding although it could be multiple since we batch sends
         * when waiting for the in flight request to return, so this number
         * may not be accurate but it really doesn't matter that much since
         * it's more or less a zero/non-zero comparison to determine whether
         * we can shutdown the socket
         */
        if (FCB->SendIrp.InFlightRequest)
            InfoReq->Information.Ulong++;
        break;

        default:
            AFD_DbgPrint(MIN_TRACE,("Unknown info id %x\n",
                                    InfoReq->InformationClass));
            Status = STATUS_INVALID_PARAMETER;
            break;
        }
    } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        AFD_DbgPrint(MIN_TRACE,("Exception executing GetInfo\n"));
        Status = STATUS_INVALID_PARAMETER;
    } _SEH2_END;

    AFD_DbgPrint(MID_TRACE,("Returning %x\n", Status));

    return UnlockAndMaybeComplete( FCB, Status, Irp, 0 );
}

NTSTATUS NTAPI
AfdSetInfo( PDEVICE_OBJECT DeviceObject, PIRP Irp,
            PIO_STACK_LOCATION IrpSp ) {
    NTSTATUS Status = STATUS_SUCCESS;
    PAFD_INFO InfoReq = LockRequest(Irp, IrpSp, FALSE, NULL);
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;
    PCHAR NewBuffer;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB)) return LostSocket(Irp);

    if (!InfoReq)
        return UnlockAndMaybeComplete(FCB, STATUS_NO_MEMORY, Irp, 0);

    _SEH2_TRY {
        switch (InfoReq->InformationClass) {
            case AFD_INFO_BLOCKING_MODE:
                AFD_DbgPrint(MID_TRACE,("Blocking mode set to %u\n", InfoReq->Information.Boolean));
                FCB->NonBlocking = InfoReq->Information.Boolean;
                break;
            case AFD_INFO_INLINING_MODE:
                FCB->OobInline = InfoReq->Information.Boolean;
                break;
            case AFD_INFO_RECEIVE_WINDOW_SIZE:
                if (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
                {
                    {
                        UINT PreviousSize = FCB->Recv.Size;
                        UINT PreviousReportedSize = FCB->ReportedReceiveWindowSize;

                        FCB->Recv.Size = InfoReq->Information.Ulong;
                        if (InfoReq->Information.Ulong > 0 && InfoReq->Information.Ulong < 0xFFFF)
                            FCB->ReportedReceiveWindowSize = InfoReq->Information.Ulong;
                        Status = AfdRearmDatagram(FCB);
                        if (NT_SUCCESS(Status))
                            Status = AfdApplyDatagramReceiveWindow(FCB);
                        if (!NT_SUCCESS(Status))
                        {
                            FCB->Recv.Size = PreviousSize;
                            FCB->ReportedReceiveWindowSize = PreviousReportedSize;
                        }
                    }
                }
                else if (FCB->SharedData.State == SOCKET_STATE_CONNECTED)
                {
                    /* FIXME: likely not right, check tcpip.sys for TDI_QUERY_MAX_DATAGRAM_INFO */
                    if (InfoReq->Information.Ulong > 0 && InfoReq->Information.Ulong < 0xFFFF &&
                        InfoReq->Information.Ulong != FCB->ReportedReceiveWindowSize)
                    {
                        if (InfoReq->Information.Ulong == FCB->Recv.Size)
                        {
                            FCB->PendingReceiveWindowSize = 0;
                            FCB->ReportedReceiveWindowSize = InfoReq->Information.Ulong;
                            break;
                        }

                        if (FCB->Recv.Window &&
                            InfoReq->Information.Ulong > FCB->ReceiveWindowAllocationSize)
                        {
                            Status = STATUS_INVALID_PARAMETER;
                        }
                        else
                        {
                            FCB->PendingReceiveWindowSize = InfoReq->Information.Ulong;
                            FCB->ReportedReceiveWindowSize = InfoReq->Information.Ulong;

                            if (!FCB->ReceiveIrp.InFlightRequest)
                                AfdTryApplyPendingReceiveWindow(FCB);
                        }
                    }
                    else
                    {
                        Status = STATUS_SUCCESS;
                    }
                }
                else
                {
                    if (InfoReq->Information.Ulong > 0 && InfoReq->Information.Ulong < 0xFFFF &&
                        !FCB->Recv.Window)
                    {
                        FCB->Recv.Size = InfoReq->Information.Ulong;
                        FCB->ReportedReceiveWindowSize = InfoReq->Information.Ulong;
                    }
                    Status = STATUS_SUCCESS;
                }
                break;
            case AFD_INFO_SEND_WINDOW_SIZE:
                if (FCB->SharedData.State == SOCKET_STATE_CONNECTED ||
                    FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
                {
                    if (InfoReq->Information.Ulong > 0 && InfoReq->Information.Ulong < 0xFFFF &&
                        InfoReq->Information.Ulong != FCB->Send.Size)
                    {
                        NewBuffer = ExAllocatePoolWithTag(PagedPool,
                                                          InfoReq->Information.Ulong * 2,
                                                          TAG_AFD_DATA_BUFFER);

                        if (NewBuffer)
                        {
                            if (FCB->Send.BytesUsed > InfoReq->Information.Ulong * 2)
                                FCB->Send.BytesUsed = InfoReq->Information.Ulong * 2;

                            if (FCB->Send.Window)
                            {
                                RtlCopyMemory(NewBuffer,
                                              FCB->Send.Window,
                                              FCB->Send.BytesUsed);

                                ExFreePoolWithTag(FCB->Send.Window, TAG_AFD_DATA_BUFFER);
                            }

                            FCB->Send.Size = InfoReq->Information.Ulong;
                            FCB->Send.Window = NewBuffer;

                            Status = STATUS_SUCCESS;
                        }
                        else
                        {
                            Status = STATUS_NO_MEMORY;
                        }
                    }
                    else
                    {
                        Status = STATUS_SUCCESS;
                    }
                }
                else
                {
                    Status = STATUS_SUCCESS;
                }
                break;
            default:
                AFD_DbgPrint(MIN_TRACE,("Unknown request %u\n", InfoReq->InformationClass));
                break;
        }
    } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        AFD_DbgPrint(MIN_TRACE,("Exception executing SetInfo\n"));
        Status = STATUS_INVALID_PARAMETER;
    } _SEH2_END;

    AFD_DbgPrint(MID_TRACE,("Returning %x\n", Status));

    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}

static
VOID
AfdReportConnectedSource(
    _In_ PAFD_FCB FCB,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    static const USHORT Zero[8];
    PTDI_ADDRESS_INFO Info = Irp->UserBuffer;
    ULONG Length = IrpSp->Parameters.DeviceIoControl.OutputBufferLength;
    PTDI_ADDRESS_IP Ip;
    PTDI_ADDRESS_IP6 Ip6;

    if (Length < FIELD_OFFSET(TDI_ADDRESS_INFO, Address.Address[0].Address) + sizeof(TDI_ADDRESS_IP))
        return;

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForWrite(Info, Length, 1);
        if (Info->Address.TAAddressCount != 0 &&
            Info->Address.Address[0].AddressType == TDI_ADDRESS_TYPE_IP &&
            Info->Address.Address[0].AddressLength >= sizeof(TDI_ADDRESS_IP))
        {
            Ip = (PTDI_ADDRESS_IP)Info->Address.Address[0].Address;
            if (Ip->in_addr == 0)
                Ip->in_addr = FCB->ConnectedSourceAddress;
        }
        else if (Length >= FIELD_OFFSET(TDI_ADDRESS_INFO, Address.Address[0].Address) + sizeof(TDI_ADDRESS_IP6) &&
                 Info->Address.TAAddressCount != 0 &&
                 Info->Address.Address[0].AddressType == TDI_ADDRESS_TYPE_IP6 &&
                 Info->Address.Address[0].AddressLength >= sizeof(TDI_ADDRESS_IP6))
        {
            Ip6 = (PTDI_ADDRESS_IP6)Info->Address.Address[0].Address;
            if (RtlCompareMemory(Ip6->sin6_addr, Zero, sizeof(Zero)) == sizeof(Zero))
            {
                RtlCopyMemory(Ip6->sin6_addr, FCB->ConnectedSource6, sizeof(Ip6->sin6_addr));
                Ip6->sin6_scope_id = FCB->ConnectedSourceScope;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;
}

static
NTSTATUS
AfdQuerySockName(
    _In_ PFILE_OBJECT FileObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PMDL Mdl;

    Mdl = IoAllocateMdl( Irp->UserBuffer,
                         IrpSp->Parameters.DeviceIoControl.OutputBufferLength,
                         FALSE,
                         FALSE,
                         NULL );
    if( Mdl == NULL )
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY {
        MmProbeAndLockPages( Mdl, Irp->RequestorMode, IoModifyAccess );
    } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        AFD_DbgPrint(MIN_TRACE, ("MmProbeAndLockPages() failed.\n"));
        Status = _SEH2_GetExceptionCode();
    } _SEH2_END;

    if( !NT_SUCCESS(Status) ) {
        IoFreeMdl( Mdl );
        return Status;
    }

    return TdiQueryInformation( FileObject, TDI_QUERY_ADDRESS_INFO, Mdl );
}

NTSTATUS NTAPI
AfdGetSockName( PDEVICE_OBJECT DeviceObject, PIRP Irp,
                PIO_STACK_LOCATION IrpSp ) {
    NTSTATUS Status;
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(Irp->MdlAddress == NULL);

    if( !SocketAcquireStateLock( FCB ) ) return LostSocket( Irp );

    if( FCB->AddressFile.Object == NULL && FCB->Connection.Object == NULL ) {
         return UnlockAndMaybeComplete( FCB, STATUS_INVALID_PARAMETER, Irp, 0 );
    }

    Status = AfdQuerySockName( FCB->Connection.Object
                                 ? FCB->Connection.Object
                                 : FCB->AddressFile.Object,
                               Irp,
                               IrpSp );

    if( !NT_SUCCESS(Status) && FCB->Connection.Object && FCB->AddressFile.Object ) {
        Status = AfdQuerySockName( FCB->AddressFile.Object, Irp, IrpSp );
    }

    if (NT_SUCCESS(Status) && (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) && FCB->RemoteAddress &&
        (FCB->ConnectedSourceAddress || FCB->ConnectedSource6[0] || FCB->ConnectedSource6[7]))
    {
        AfdReportConnectedSource(FCB, Irp, IrpSp);
    }

    return UnlockAndMaybeComplete( FCB, Status, Irp, 0 );
}

NTSTATUS NTAPI
AfdGetPeerName( PDEVICE_OBJECT DeviceObject, PIRP Irp,
                PIO_STACK_LOCATION IrpSp ) {
    NTSTATUS Status;
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;

    UNREFERENCED_PARAMETER(DeviceObject);

    if( !SocketAcquireStateLock( FCB ) ) return LostSocket( Irp );

    if (FCB->RemoteAddress == NULL) {
        AFD_DbgPrint(MIN_TRACE,("Invalid parameter\n"));
        return UnlockAndMaybeComplete( FCB, STATUS_INVALID_PARAMETER, Irp, 0 );
    }

    if (IrpSp->Parameters.DeviceIoControl.OutputBufferLength >= TaLengthOfTransportAddress(FCB->RemoteAddress))
    {
        Status = AfdCopyToUserBuffer(Irp, FCB->RemoteAddress, TaLengthOfTransportAddress(FCB->RemoteAddress));
    }
    else
    {
        AFD_DbgPrint(MIN_TRACE,("Buffer too small\n"));
        Status = STATUS_BUFFER_TOO_SMALL;
    }

    return UnlockAndMaybeComplete( FCB, Status, Irp, 0 );
}

NTSTATUS
AfdApplyQosMarking(PAFD_FCB FCB)
{
    ULONG Dscp = FCB->QosDscp;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(FCB->Mutex.OwnerThread == KeGetCurrentThread());
    ASSERT(Dscp == QOS_MARK_UNMARKED || Dscp <= QOS_MARK_DSCP_LAST);

    if (FCB->AddressFile.Object)
    {
        Status = TdiSetInformationEx(FCB->AddressFile.Object, CL_TL_ENTITY, 0, INFO_CLASS_PROTOCOL,
                                     INFO_TYPE_ADDRESS_OBJECT, AO_OPTION_QOS_DSCP, &Dscp, sizeof(Dscp));
    }
    if (NT_SUCCESS(Status) && FCB->Connection.Object)
    {
        Status = TdiSetInformationEx(FCB->Connection.Object, CO_TL_ENTITY, 0, INFO_CLASS_PROTOCOL,
                                     INFO_TYPE_CONNECTION, TCP_SOCKET_QOS_DSCP, &Dscp, sizeof(Dscp));
    }
    return Status;
}

NTSTATUS NTAPI
AfdSetQosDscp(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    NTSTATUS Status;
    ULONG Dscp;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Irp->RequestorMode == KernelMode);
    ASSERT(IrpSp->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL);

    if (!FCB || IrpSp->Parameters.DeviceIoControl.InputBufferLength != sizeof(ULONG))
    {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }
    Dscp = *(PULONG)Irp->AssociatedIrp.SystemBuffer;
    if (Dscp != QOS_MARK_UNMARKED && Dscp > QOS_MARK_DSCP_LAST)
    {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);

    FCB->QosDscp = Dscp;
    Status = AfdApplyQosMarking(FCB);
    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}
