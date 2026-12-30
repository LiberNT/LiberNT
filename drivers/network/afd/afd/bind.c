/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             drivers/net/afd/afd/bind.c
 * PURPOSE:          Ancillary functions driver
 * PROGRAMMER:       Art Yerkes (ayerkes@speakeasy.net)
 * UPDATE HISTORY:
 * 20040708 Created
 */

#include "afd.h"

NTSTATUS WarmSocketForBind( PAFD_FCB FCB, ULONG ShareType ) {
    NTSTATUS Status;
    ULONG ReceiveWindowAllocationSize;

    AFD_DbgPrint(MID_TRACE,("Called (AF %u)\n",
                            FCB->LocalAddress->Address[0].AddressType));

    if( !FCB->TdiDeviceName.Length || !FCB->TdiDeviceName.Buffer ) {
        AFD_DbgPrint(MIN_TRACE,("Null Device\n"));
        return STATUS_NO_SUCH_DEVICE;
    }
    if( !FCB->LocalAddress ) {
        AFD_DbgPrint(MIN_TRACE,("No local address\n"));
        return STATUS_INVALID_PARAMETER;
    }

    Status = TdiOpenAddressFile(&FCB->TdiDeviceName,
                                FCB->LocalAddress,
                                ShareType,
                                &FCB->AddressFile.Handle,
                                &FCB->AddressFile.Object );
    if (!NT_SUCCESS(Status))
        return Status;

    if (FCB->QosDscp != QOS_MARK_UNMARKED && !NT_SUCCESS(AfdApplyQosMarking(FCB)))
        AFD_DbgPrint(MIN_TRACE,("QoS marking of the new address file failed\n"));

    if (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
    {
        if (NT_SUCCESS(Status) && !FCB->Recv.Window)
        {
            ReceiveWindowAllocationSize = AfdReceiveWindowSize;

            /* dev-nt6-1: NonPagedPool — tcpip's DGDeliverData runs from
             * the network RX DPC at DISPATCH_LEVEL and writes into this
             * buffer via RtlCopyMemory. PagedPool would bugcheck 0x50
             * (PAGE_FAULT_IN_NONPAGED_AREA) on first delivery. The
             * latent bug only surfaced once the NDIS 6 bridge actually
             * delivered packets up the stack. */
            FCB->Recv.Window = ExAllocatePoolWithTag(NonPagedPool,
                                                     ReceiveWindowAllocationSize,
                                                     TAG_AFD_DATA_BUFFER);

            if (!FCB->Recv.Window)
                Status = STATUS_NO_MEMORY;
            else
                FCB->ReceiveWindowAllocationSize = ReceiveWindowAllocationSize;
        }

        if (NT_SUCCESS(Status) && !FCB->RecvControl)
        {
            FCB->RecvControl = ExAllocatePoolWithTag(NonPagedPool,
                                                     AFD_RECV_CONTROL_SIZE,
                                                     TAG_AFD_DATA_BUFFER);
            if (!FCB->RecvControl)
                Status = STATUS_NO_MEMORY;
        }

        if (NT_SUCCESS(Status))
        {
            Status = AfdApplyDatagramReceiveWindow(FCB);
            if (NT_SUCCESS(Status))
                Status = AfdRearmDatagram(FCB);
        }
    }

    AFD_DbgPrint(MID_TRACE,("Returning %x\n", Status));

    return Status;
}

NTSTATUS NTAPI
AfdBindSocket(PDEVICE_OBJECT DeviceObject, PIRP Irp,
              PIO_STACK_LOCATION IrpSp) {
    NTSTATUS Status = STATUS_SUCCESS;
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;
    PAFD_BIND_DATA BindReq;
    HANDLE UserHandle = NULL;

    UNREFERENCED_PARAMETER(DeviceObject);

    AFD_DbgPrint(MID_TRACE,("Called\n"));

    if( !SocketAcquireStateLock( FCB ) ) return LostSocket( Irp );
    if( FCB->SuperAcceptIrp )
        return UnlockAndMaybeComplete( FCB, STATUS_INVALID_PARAMETER, Irp, 0 );
    if( !(BindReq = LockRequest( Irp, IrpSp, FALSE, NULL )) )
        return UnlockAndMaybeComplete( FCB, STATUS_NO_MEMORY,
                                       Irp, 0 );

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < FIELD_OFFSET(AFD_BIND_DATA, Address) ||
        !TaIsValidTransportAddress(&BindReq->Address,
                                   IrpSp->Parameters.DeviceIoControl.InputBufferLength -
                                   FIELD_OFFSET(AFD_BIND_DATA, Address)))
    {
        return UnlockAndMaybeComplete( FCB, STATUS_INVALID_PARAMETER, Irp, 0 );
    }

    if (FCB->LocalAddress)
    {
        ExFreePoolWithTag(FCB->LocalAddress, TAG_AFD_TRANSPORT_ADDRESS);
    }

    FCB->LocalAddress = TaCopyTransportAddress( &BindReq->Address );

    if( FCB->LocalAddress )
        Status = TdiBuildConnectionInfo( &FCB->AddressFrom,
                                         FCB->LocalAddress );

    if( NT_SUCCESS(Status) )
        Status = WarmSocketForBind( FCB, BindReq->ShareType );
    AFD_DbgPrint(MID_TRACE,("FCB->Flags %x\n", FCB->Flags));

    if (NT_SUCCESS(Status) && Irp->RequestorMode == KernelMode)
    {
        FCB->SharedData.State = SOCKET_STATE_BOUND;
    }
    else if (NT_SUCCESS(Status))
    {
        Status = ObOpenObjectByPointer(FCB->AddressFile.Object,
                                       0,
                                       NULL,
                                       GENERIC_READ | GENERIC_WRITE,
                                       *IoFileObjectType,
                                       KernelMode,
                                       &UserHandle);
        if (NT_SUCCESS(Status))
            FCB->SharedData.State = SOCKET_STATE_BOUND;
    }

    /* MSAFD relies on us returning the address file handle in the IOSB */
    return UnlockAndMaybeComplete( FCB, Status, Irp,
                                   (ULONG_PTR)UserHandle);
}
