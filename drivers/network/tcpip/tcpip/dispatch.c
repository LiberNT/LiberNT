/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS TCP/IP protocol driver
 * FILE:        tcpip/dispatch.h
 * PURPOSE:     TDI dispatch routines
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 *              Ahmed ARIF (arif.ing@outlook.com)
 * REVISIONS:
 *   CSH 01/08-2000 Created
 * TODO:        Validate device object in all dispatch routines
 */

#include "precomp.h"

#include <datagram.h>
#include <pseh/pseh2.h>
#include <tcpip_undoc.h>
#include <libernt/drivers/qosmark.h>
#include <libernt/drivers/udprecv.h>

C_ASSERT(TCP_SOCKET_QOS_DSCP == AO_OPTION_QOS_DSCP);

typedef struct _QUERY_HW_WORK_ITEM {
    PIO_WORKITEM WorkItem;
    PIRP Irp;
    PIO_STACK_LOCATION IrpSp;
    PIP_INTERFACE Interface;
    LARGE_INTEGER StartTime;
    ULONG RemoteIP;
} QUERY_HW_WORK_ITEM, *PQUERY_HW_WORK_ITEM;

NTSTATUS IRPFinish( PIRP Irp, NTSTATUS Status ) {
    KIRQL OldIrql;

    if (Status != STATUS_PENDING) {
        Irp->IoStatus.Status = Status;
        IoAcquireCancelSpinLock(&OldIrql);
        (void)IoSetCancelRoutine( Irp, NULL );
        IoReleaseCancelSpinLock(OldIrql);

        IoCompleteRequest( Irp, IO_NETWORK_INCREMENT );
    }

    return Status;
}

static NTSTATUS
CheckRequest(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTRANSPORT_CONTEXT Transport;
    KIRQL Irql;
    NTSTATUS Status;

    IoAcquireCancelSpinLock(&Irql);
    Transport = Stack->FileObject->FsContext;
    Status = !Transport || Irp->Cancel || Transport->CancelIrps ? STATUS_CANCELLED : STATUS_SUCCESS;
    IoReleaseCancelSpinLock(Irql);
    return Status;
}

VOID DispDataRequestComplete(
    PVOID Context,
    NTSTATUS Status,
    ULONG Count)
/*
 * FUNCTION: Completes a send/receive IRP
 * ARGUMENTS:
 *     Context = Pointer to context information (IRP)
 *     Status  = Status of the request
 *     Count   = Number of bytes sent or received
 */
{
    PIRP Irp = Context;

    TI_DbgPrint(DEBUG_IRP, ("Called for irp %x (%x, %d).\n",
			    Irp, Status, Count));

    Irp->IoStatus.Status      = Status;
    Irp->IoStatus.Information = Count;

    TI_DbgPrint(MID_TRACE, ("Irp->IoStatus.Status = %x\n",
			    Irp->IoStatus.Status));
    TI_DbgPrint(MID_TRACE, ("Irp->IoStatus.Information = %d\n",
			    Irp->IoStatus.Information));
    TI_DbgPrint(DEBUG_IRP, ("Completing IRP at (0x%X).\n", Irp));

    IRPFinish(Irp, Status);

    TI_DbgPrint(DEBUG_IRP, ("Done Completing IRP\n"));
}

NTSTATUS DispTdiAccept(
  PIRP Irp)
/*
 * FUNCTION: TDI_ACCEPT handler
 * ARGUMENTS:
 *     Irp = Pointer to an I/O request packet
 * RETURNS:
 *     Status of operation
 */
{
  TI_DbgPrint(DEBUG_IRP, ("Called.\n"));

  return STATUS_NOT_IMPLEMENTED;
}


NTSTATUS
DispTdiAssociateAddress(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTDI_REQUEST_KERNEL_ASSOCIATE Parameters = (PTDI_REQUEST_KERNEL_ASSOCIATE)&Stack->Parameters;
    PTRANSPORT_CONTEXT Transport = Stack->FileObject->FsContext;
    PTRANSPORT_CONTEXT Address;
    PFILE_OBJECT File;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Transport || !Transport->Handle.ConnectionContext)
        return STATUS_INVALID_PARAMETER;
    Status = ObReferenceObjectByHandle(Parameters->AddressHandle, 0, *IoFileObjectType, KernelMode, (PVOID *)&File, NULL);
    if (!NT_SUCCESS(Status))
        return STATUS_INVALID_PARAMETER;
    Address = File->FsContext;
    Status = STATUS_INVALID_PARAMETER;
    if ((ULONG_PTR)File->FsContext2 == TDI_TRANSPORT_ADDRESS_FILE && Address && Address->Handle.AddressHandle)
        Status = TCPAssociate(Transport->Handle.ConnectionContext, Address->Handle.AddressHandle);
    ObDereferenceObject(File);
    return Status;
}

NTSTATUS DispTdiConnect(
  PIRP Irp)
/*
 * FUNCTION: TDI_CONNECT handler
 * ARGUMENTS:
 *     Irp = Pointer to an I/O request packet
 * RETURNS:
 *     Status of operation
 */
{
  PCONNECTION_ENDPOINT Connection;
  PTDI_REQUEST_KERNEL Parameters;
  PTRANSPORT_CONTEXT TranContext;
  PIO_STACK_LOCATION IrpSp;
  NTSTATUS Status;

  TI_DbgPrint(DEBUG_IRP, ("Called.\n"));

  IrpSp = IoGetCurrentIrpStackLocation(Irp);

  IoMarkIrpPending(Irp);

  /* Get associated connection endpoint file object. Quit if none exists */

  TranContext = IrpSp->FileObject->FsContext;
  if (!TranContext) {
    TI_DbgPrint(MID_TRACE, ("Bad transport context.\n"));
    Status = STATUS_INVALID_PARAMETER;
    goto done;
  }

  Connection = (PCONNECTION_ENDPOINT)TranContext->Handle.ConnectionContext;
  if (!Connection) {
    TI_DbgPrint(MID_TRACE, ("No connection endpoint file object.\n"));
    Status = STATUS_INVALID_PARAMETER;
    goto done;
  }

  Parameters = (PTDI_REQUEST_KERNEL)&IrpSp->Parameters;

  Status = CheckRequest(Irp);

  if (NT_SUCCESS(Status)) {
      Status = TCPConnect(
          TranContext->Handle.ConnectionContext,
          Parameters->RequestConnectionInformation,
          Parameters->ReturnConnectionInformation,
          DispDataRequestComplete,
          Irp );
  }

done:
  if (Status != STATUS_PENDING) {
      DispDataRequestComplete(Irp, Status, 0);
  }

  TI_DbgPrint(MAX_TRACE, ("TCP Connect returned %08x\n", Status));

  return STATUS_PENDING;
}


NTSTATUS DispTdiDisassociateAddress(
  PIRP Irp)
/*
 * FUNCTION: TDI_DISASSOCIATE_ADDRESS handler
 * ARGUMENTS:
 *     Irp = Pointer to an I/O request packet
 * RETURNS:
 *     Status of operation
 */
{
  PCONNECTION_ENDPOINT Connection;
  PTRANSPORT_CONTEXT TranContext;
  PIO_STACK_LOCATION IrpSp;

  TI_DbgPrint(DEBUG_IRP, ("Called.\n"));

  IrpSp = IoGetCurrentIrpStackLocation(Irp);

  /* Get associated connection endpoint file object. Quit if none exists */

  TranContext = IrpSp->FileObject->FsContext;
  if (!TranContext) {
    TI_DbgPrint(MID_TRACE, ("Bad transport context.\n"));
    return STATUS_INVALID_PARAMETER;
  }

  Connection = (PCONNECTION_ENDPOINT)TranContext->Handle.ConnectionContext;
  if (!Connection) {
    TI_DbgPrint(MID_TRACE, ("No connection endpoint file object.\n"));
    return STATUS_INVALID_PARAMETER;
  }

  /* NO-OP because we need the address to deallocate the port when the connection closes */

  return STATUS_SUCCESS;
}


NTSTATUS DispTdiDisconnect(
  PIRP Irp)
/*
 * FUNCTION: TDI_DISCONNECT handler
 * ARGUMENTS:
 *     Irp = Pointer to an I/O request packet
 * RETURNS:
 *     Status of operation
 */
{
  NTSTATUS Status;
  PTDI_REQUEST_KERNEL_DISCONNECT DisReq;
  PCONNECTION_ENDPOINT Connection;
  PTRANSPORT_CONTEXT TranContext;
  PIO_STACK_LOCATION IrpSp;

  TI_DbgPrint(DEBUG_IRP, ("Called.\n"));

  IrpSp = IoGetCurrentIrpStackLocation(Irp);
  DisReq = (PTDI_REQUEST_KERNEL_DISCONNECT)&IrpSp->Parameters;

  IoMarkIrpPending(Irp);

  /* Get associated connection endpoint file object. Quit if none exists */

  TranContext = IrpSp->FileObject->FsContext;
  if (!TranContext) {
    TI_DbgPrint(MID_TRACE, ("Bad transport context.\n"));
    Status = STATUS_INVALID_PARAMETER;
    goto done;
  }

  Connection = (PCONNECTION_ENDPOINT)TranContext->Handle.ConnectionContext;
  if (!Connection) {
    TI_DbgPrint(MID_TRACE, ("No connection endpoint file object.\n"));
    Status = STATUS_INVALID_PARAMETER;
    goto done;
  }

  Status = CheckRequest(Irp);

  if (NT_SUCCESS(Status))
  {
      Status = TCPDisconnect(TranContext->Handle.ConnectionContext,
                             DisReq->RequestFlags,
                             DisReq->RequestSpecific,
                             DisReq->RequestConnectionInformation,
                             DisReq->ReturnConnectionInformation,
                             DispDataRequestComplete,
                             Irp);
  }

done:
   if (Status != STATUS_PENDING) {
       DispDataRequestComplete(Irp, Status, 0);
   }

  TI_DbgPrint(MAX_TRACE, ("TCP Disconnect returned %08x\n", Status));

  return STATUS_PENDING;
}


NTSTATUS
DispTdiListen(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTRANSPORT_CONTEXT Transport = Stack->FileObject->FsContext;
    NTSTATUS Status = STATUS_INVALID_CONNECTION;

    IoMarkIrpPending(Irp);
    if (Transport && Transport->Handle.ConnectionContext)
    {
        Status = CheckRequest(Irp);
        if (NT_SUCCESS(Status))
            Status = TCPPostListen(Transport->Handle.ConnectionContext, (PTDI_REQUEST_KERNEL)&Stack->Parameters, DispDataRequestComplete, Irp);
    }
    if (Status != STATUS_PENDING)
        DispDataRequestComplete(Irp, Status, 0);
    return STATUS_PENDING;
}

NTSTATUS DispTdiQueryInformation(
  PDEVICE_OBJECT DeviceObject,
  PIRP Irp)
/*
 * FUNCTION: TDI_QUERY_INFORMATION handler
 * ARGUMENTS:
 *     DeviceObject = Pointer to device object structure
 *     Irp          = Pointer to an I/O request packet
 * RETURNS:
 *     Status of operation
 */
{
  PTDI_REQUEST_KERNEL_QUERY_INFORMATION Parameters;
  PTRANSPORT_CONTEXT TranContext;
  PIO_STACK_LOCATION IrpSp;

  TI_DbgPrint(DEBUG_IRP, ("Called.\n"));

  IrpSp = IoGetCurrentIrpStackLocation(Irp);
  Parameters = (PTDI_REQUEST_KERNEL_QUERY_INFORMATION)&IrpSp->Parameters;

  TranContext = IrpSp->FileObject->FsContext;
  if (!TranContext) {
    TI_DbgPrint(MID_TRACE, ("Bad transport context.\n"));
    return STATUS_INVALID_PARAMETER;
  }

  switch (Parameters->QueryType)
  {
    case TDI_QUERY_PROVIDER_INFO:
      {
        PTDI_PROVIDER_INFO ProviderInfo;

        if (DeviceObject == IPDeviceObject)
          return STATUS_NOT_IMPLEMENTED;

        if (MmGetMdlByteCount(Irp->MdlAddress) < sizeof(*ProviderInfo)) {
          TI_DbgPrint(MID_TRACE, ("MDL buffer too small.\n"));
          return STATUS_BUFFER_TOO_SMALL;
        }

        ProviderInfo = (PTDI_PROVIDER_INFO)MmGetSystemAddressForMdl(Irp->MdlAddress);
        RtlZeroMemory(ProviderInfo, sizeof(*ProviderInfo));

        ProviderInfo->Version = 2;
        ProviderInfo->MaxSendSize = 0x3FFFFFFF;
        ProviderInfo->MaxConnectionUserData = 0;
        ProviderInfo->MaxDatagramSize = DeviceObject == UDPDeviceObject ? 65507 : 65515;
        ProviderInfo->ServiceFlags = TDI_SERVICE_CONNECTION_MODE |
                                     TDI_SERVICE_ORDERLY_RELEASE |
                                     TDI_SERVICE_CONNECTIONLESS_MODE |
                                     TDI_SERVICE_ERROR_FREE_DELIVERY |
                                     TDI_SERVICE_BROADCAST_SUPPORTED |
                                     TDI_SERVICE_DELAYED_ACCEPTANCE |
                                     TDI_SERVICE_EXPEDITED_DATA |
                                     TDI_SERVICE_NO_ZERO_LENGTH |
                                     TDI_SERVICE_DGRAM_CONNECTION |
                                     TDI_SERVICE_FORCE_ACCESS_CHECK |
                                     TDI_SERVICE_DIRECT_ACCEPT |
                                     TDI_SERVICE_ADDRESS_SECURITY;
        if (DeviceObject == TCPDeviceObject)
          ProviderInfo->ServiceFlags |= TDI_SERVICE_NO_PUSH;
        ProviderInfo->MinimumLookaheadData = 1;
        ProviderInfo->MaximumLookaheadData = 65535;
        ProviderInfo->NumberOfResources = 0;

        return STATUS_SUCCESS;
      }

    case TDI_QUERY_ADDRESS_INFO:
      {
        PTDI_ADDRESS_INFO AddressInfo;
        PADDRESS_FILE AddrFile;
        PTA_IP_ADDRESS Address;
        PCONNECTION_ENDPOINT Endpoint = NULL;
        IP_ADDRESS LocalAddress;


        if (MmGetMdlByteCount(Irp->MdlAddress) <
            (FIELD_OFFSET(TDI_ADDRESS_INFO, Address.Address[0].Address) +
             sizeof(TDI_ADDRESS_IP))) {
          TI_DbgPrint(MID_TRACE, ("MDL buffer too small.\n"));
          return STATUS_BUFFER_TOO_SMALL;
        }

        AddressInfo = (PTDI_ADDRESS_INFO)MmGetSystemAddressForMdl(Irp->MdlAddress);
		Address = (PTA_IP_ADDRESS)&AddressInfo->Address;

        switch ((ULONG_PTR)IrpSp->FileObject->FsContext2) {
          case TDI_TRANSPORT_ADDRESS_FILE:
            AddrFile = (PADDRESS_FILE)TranContext->Handle.AddressHandle;
            if (AddrFile == NULL)
            {
                TI_DbgPrint(MIN_TRACE, ("FIXME: No address file object.\n"));
                ASSERT(AddrFile != NULL);
                return STATUS_INVALID_PARAMETER;
            }

            LocalAddress = AddrFile->Address;
            if (AddrFile->Family == TDI_ADDRESS_TYPE_IP6)
                TCPMapToDualStack(&LocalAddress);
            return AddrBuildTransportAddress(&LocalAddress, AddrFile->Port,
                                             (PTRANSPORT_ADDRESS)Address,
                                             MmGetMdlByteCount(Irp->MdlAddress) -
                                             FIELD_OFFSET(TDI_ADDRESS_INFO, Address));

          case TDI_CONNECTION_FILE:
            Endpoint =
				(PCONNECTION_ENDPOINT)TranContext->Handle.ConnectionContext;
            if (Endpoint == NULL || Endpoint->AddressFile == NULL)
            {
                TI_DbgPrint(MIN_TRACE, ("No connection endpoint file object.\n"));
                return STATUS_INVALID_PARAMETER;
            }

            if (NT_SUCCESS(TCPGetSockAddress(Endpoint,
                                             (PTRANSPORT_ADDRESS)Address,
                                             MmGetMdlByteCount(Irp->MdlAddress) -
                                             FIELD_OFFSET(TDI_ADDRESS_INFO, Address),
                                             FALSE)) &&
                Address->Address[0].Address[0].sin_port)
            {
                return STATUS_SUCCESS;
            }

            LocalAddress = Endpoint->AddressFile->Address;
            if (Endpoint->AddressFile->Family == TDI_ADDRESS_TYPE_IP6)
                TCPMapToDualStack(&LocalAddress);
            return AddrBuildTransportAddress(&LocalAddress,
                                             Endpoint->AddressFile->Port,
                                             (PTRANSPORT_ADDRESS)Address,
                                             MmGetMdlByteCount(Irp->MdlAddress) -
                                             FIELD_OFFSET(TDI_ADDRESS_INFO, Address));

          default:
            TI_DbgPrint(MIN_TRACE, ("Invalid transport context\n"));
            return STATUS_INVALID_PARAMETER;
        }
      }

    case TDI_QUERY_CONNECTION_INFO:
      {
        PTDI_CONNECTION_INFO ConnectionInfo;
        //PCONNECTION_ENDPOINT Endpoint;

        if (MmGetMdlByteCount(Irp->MdlAddress) < sizeof(*ConnectionInfo)) {
          TI_DbgPrint(MID_TRACE, ("MDL buffer too small.\n"));
          return STATUS_BUFFER_TOO_SMALL;
        }

        ConnectionInfo = (PTDI_CONNECTION_INFO)
          MmGetSystemAddressForMdl(Irp->MdlAddress);

        switch ((ULONG_PTR)IrpSp->FileObject->FsContext2) {
          case TDI_CONNECTION_FILE:
            //Endpoint = (PCONNECTION_ENDPOINT)TranContext->Handle.ConnectionContext;
            RtlZeroMemory(ConnectionInfo, sizeof(*ConnectionInfo));
            return STATUS_SUCCESS;

          default:
            TI_DbgPrint(MIN_TRACE, ("Invalid transport context\n"));
            return STATUS_INVALID_PARAMETER;
        }
      }

      case TDI_QUERY_MAX_DATAGRAM_INFO:
      {
          PTDI_MAX_DATAGRAM_INFO MaxDatagramInfo;

          if (MmGetMdlByteCount(Irp->MdlAddress) < sizeof(*MaxDatagramInfo)) {
              TI_DbgPrint(MID_TRACE, ("MDL buffer too small.\n"));
              return STATUS_BUFFER_TOO_SMALL;
          }

          MaxDatagramInfo = (PTDI_MAX_DATAGRAM_INFO)
            MmGetSystemAddressForMdl(Irp->MdlAddress);

          MaxDatagramInfo->MaxDatagramSize = 0xFFFF;

          return STATUS_SUCCESS;
     }
  }

  return STATUS_NOT_IMPLEMENTED;
}


NTSTATUS
DispTdiReceive(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTDI_REQUEST_KERNEL_RECEIVE Receive = (PTDI_REQUEST_KERNEL_RECEIVE)&Stack->Parameters;
    PTRANSPORT_CONTEXT Transport = Stack->FileObject->FsContext;
    NTSTATUS Status;
    ULONG Bytes = 0;

    IoMarkIrpPending(Irp);
    Status = CheckRequest(Irp);
    if (NT_SUCCESS(Status))
    {
        if (PtrToUlong(Stack->FileObject->FsContext2) != TDI_CONNECTION_FILE || !Transport->Handle.ConnectionContext)
            Status = STATUS_INVALID_PARAMETER;
        else if (Receive->ReceiveLength && (!Irp->MdlAddress || Receive->ReceiveLength > MmGetMdlByteCount(Irp->MdlAddress)))
            Status = STATUS_INVALID_BUFFER_SIZE;
        else
            Status = TCPReceiveData(Transport->Handle.ConnectionContext, Irp->MdlAddress, Receive->ReceiveLength, &Bytes, Receive->ReceiveFlags, DispDataRequestComplete, Irp);
    }
    if (Status != STATUS_PENDING)
        DispDataRequestComplete(Irp, Status, Bytes);
    return STATUS_PENDING;
}

NTSTATUS
DispTdiReceiveDatagram(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTDI_REQUEST_KERNEL_RECEIVEDG Receive = (PTDI_REQUEST_KERNEL_RECEIVEDG)&Stack->Parameters;
    PTRANSPORT_CONTEXT Transport = Stack->FileObject->FsContext;
    NTSTATUS Status;
    PCHAR Data;
    ULONG Bytes = 0;

    IoMarkIrpPending(Irp);
    Status = CheckRequest(Irp);
    if (NT_SUCCESS(Status))
    {
        if (PtrToUlong(Stack->FileObject->FsContext2) != TDI_TRANSPORT_ADDRESS_FILE || !Transport->Handle.AddressHandle)
            Status = STATUS_INVALID_PARAMETER;
        else
            Status = MapTransferBuffer(Irp->MdlAddress, Receive->ReceiveLength, &Data);
    }
    if (NT_SUCCESS(Status))
        Status = DGReceiveDatagram(Transport->Handle.AddressHandle, Receive->ReceiveDatagramInformation, Data, Receive->ReceiveLength, Receive->ReceiveFlags, Receive->ReturnDatagramInformation, &Bytes, (PDATAGRAM_COMPLETION_ROUTINE)DispDataRequestComplete, Irp, Irp);
    if (Status != STATUS_PENDING)
        DispDataRequestComplete(Irp, Status, Bytes);
    return STATUS_PENDING;
}

NTSTATUS
DispTdiSend(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTDI_REQUEST_KERNEL_SEND Send = (PTDI_REQUEST_KERNEL_SEND)&Stack->Parameters;
    PTRANSPORT_CONTEXT Transport = Stack->FileObject->FsContext;
    NTSTATUS Status;
    PCHAR Data;
    ULONG Bytes = 0;

    IoMarkIrpPending(Irp);
    Status = CheckRequest(Irp);
    if (NT_SUCCESS(Status))
    {
        if (PtrToUlong(Stack->FileObject->FsContext2) != TDI_CONNECTION_FILE || !Transport->Handle.ConnectionContext)
            Status = STATUS_INVALID_PARAMETER;
        else
            Status = MapTransferBuffer(Irp->MdlAddress, Send->SendLength, &Data);
    }
    if (NT_SUCCESS(Status))
        Status = TCPSendData(Transport->Handle.ConnectionContext, Data, Send->SendLength, &Bytes, Send->SendFlags, DispDataRequestComplete, Irp);
    if (Status != STATUS_PENDING)
        DispDataRequestComplete(Irp, Status, Bytes);
    return STATUS_PENDING;
}

NTSTATUS
DispTdiSendDatagram(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTDI_REQUEST_KERNEL_SENDDG Send = (PTDI_REQUEST_KERNEL_SENDDG)&Stack->Parameters;
    PTRANSPORT_CONTEXT Transport = Stack->FileObject->FsContext;
    NTSTATUS Status;
    PADDRESS_FILE File;
    PCHAR Data;
    ULONG Bytes = 0;

    IoMarkIrpPending(Irp);
    Status = CheckRequest(Irp);
    if (NT_SUCCESS(Status))
    {
        File = Transport->Handle.AddressHandle;
        if (PtrToUlong(Stack->FileObject->FsContext2) != TDI_TRANSPORT_ADDRESS_FILE || !File || !File->Send)
            Status = STATUS_INVALID_PARAMETER;
        else
            Status = MapTransferBuffer(Irp->MdlAddress, Send->SendLength, &Data);
        if (NT_SUCCESS(Status))
            Status = File->Send(File, Send->SendDatagramInformation, Data, Send->SendLength, &Bytes);
    }
    if (Status != STATUS_PENDING)
        DispDataRequestComplete(Irp, Status, Bytes);
    return STATUS_PENDING;
}

NTSTATUS DispTdiSetEventHandler(PIRP Irp)
/*
 * FUNCTION: TDI_SET_EVENT_HANDER handler
 * ARGUMENTS:
 *     Irp = Pointer to a I/O request packet
 * RETURNS:
 *     Status of operation
 */
{
  PTDI_REQUEST_KERNEL_SET_EVENT Parameters;
  PTRANSPORT_CONTEXT TranContext;
  PIO_STACK_LOCATION IrpSp;
  PADDRESS_FILE AddrFile;
  NTSTATUS Status;

  TI_DbgPrint(DEBUG_IRP, ("Called.\n"));

  IrpSp = IoGetCurrentIrpStackLocation(Irp);

  /* Get associated address file object. Quit if none exists */

  TranContext = IrpSp->FileObject->FsContext;
  if (!TranContext) {
    TI_DbgPrint(MIN_TRACE, ("Bad transport context.\n"));
    return STATUS_INVALID_PARAMETER;
  }

  AddrFile = (PADDRESS_FILE)TranContext->Handle.AddressHandle;
  if (!AddrFile) {
    TI_DbgPrint(MIN_TRACE, ("No address file object.\n"));
    return STATUS_INVALID_PARAMETER;
  }

  Parameters = (PTDI_REQUEST_KERNEL_SET_EVENT)&IrpSp->Parameters;
  Status     = STATUS_SUCCESS;

  LockObject(AddrFile);

  /* Set the event handler. if an event handler is associated with
     a specific event, it's flag (RegisteredXxxHandler) is TRUE.
     If an event handler is not used it's flag is FALSE */
  switch (Parameters->EventType) {
  case TDI_EVENT_CONNECT:
    if (!Parameters->EventHandler) {
      AddrFile->ConnectHandlerContext    = NULL;
      AddrFile->RegisteredConnectHandler = FALSE;
    } else {
      AddrFile->ConnectHandler =
        (PTDI_IND_CONNECT)Parameters->EventHandler;
      AddrFile->ConnectHandlerContext    = Parameters->EventContext;
      AddrFile->RegisteredConnectHandler = TRUE;
    }
    break;

  case TDI_EVENT_DISCONNECT:
    if (!Parameters->EventHandler) {
      AddrFile->DisconnectHandlerContext    = NULL;
      AddrFile->RegisteredDisconnectHandler = FALSE;
    } else {
      AddrFile->DisconnectHandler =
        (PTDI_IND_DISCONNECT)Parameters->EventHandler;
      AddrFile->DisconnectHandlerContext    = Parameters->EventContext;
      AddrFile->RegisteredDisconnectHandler = TRUE;
    }
    break;

    case TDI_EVENT_ERROR:
    if (Parameters->EventHandler == NULL) {
      AddrFile->ErrorHandlerContext    = NULL;
      AddrFile->RegisteredErrorHandler = FALSE;
    } else {
      AddrFile->ErrorHandler =
        (PTDI_IND_ERROR)Parameters->EventHandler;
      AddrFile->ErrorHandlerContext    = Parameters->EventContext;
      AddrFile->RegisteredErrorHandler = TRUE;
    }
    break;

  case TDI_EVENT_RECEIVE:
    if (Parameters->EventHandler == NULL) {
      AddrFile->ReceiveHandlerContext    = NULL;
      AddrFile->RegisteredReceiveHandler = FALSE;
    } else {
      AddrFile->ReceiveHandler =
        (PTDI_IND_RECEIVE)Parameters->EventHandler;
      AddrFile->ReceiveHandlerContext    = Parameters->EventContext;
      AddrFile->RegisteredReceiveHandler = TRUE;
    }
    break;

  case TDI_EVENT_RECEIVE_DATAGRAM:
    if (Parameters->EventHandler == NULL) {
      AddrFile->ReceiveDatagramHandlerContext    = NULL;
      AddrFile->RegisteredReceiveDatagramHandler = FALSE;
    } else {
      AddrFile->ReceiveDatagramHandler =
        (PTDI_IND_RECEIVE_DATAGRAM)Parameters->EventHandler;
      AddrFile->ReceiveDatagramHandlerContext    = Parameters->EventContext;
      AddrFile->RegisteredReceiveDatagramHandler = TRUE;
    }
    break;

  case TDI_EVENT_RECEIVE_EXPEDITED:
    if (Parameters->EventHandler == NULL) {
      AddrFile->ExpeditedReceiveHandlerContext    = NULL;
      AddrFile->RegisteredExpeditedReceiveHandler = FALSE;
    } else {
      AddrFile->ExpeditedReceiveHandler =
        (PTDI_IND_RECEIVE_EXPEDITED)Parameters->EventHandler;
      AddrFile->ExpeditedReceiveHandlerContext    = Parameters->EventContext;
      AddrFile->RegisteredExpeditedReceiveHandler = TRUE;
    }
    break;

  case TDI_EVENT_CHAINED_RECEIVE:
    if (Parameters->EventHandler == NULL) {
      AddrFile->ChainedReceiveHandlerContext    = NULL;
      AddrFile->RegisteredChainedReceiveHandler = FALSE;
    } else {
      AddrFile->ChainedReceiveHandler =
        (PTDI_IND_CHAINED_RECEIVE)Parameters->EventHandler;
      AddrFile->ChainedReceiveHandlerContext    = Parameters->EventContext;
      AddrFile->RegisteredChainedReceiveHandler = TRUE;
    }
    break;

  case TDI_EVENT_CHAINED_RECEIVE_DATAGRAM:
    if (Parameters->EventHandler == NULL) {
      AddrFile->ChainedReceiveDatagramHandlerContext    = NULL;
      AddrFile->RegisteredChainedReceiveDatagramHandler = FALSE;
    } else {
      AddrFile->ChainedReceiveDatagramHandler =
        (PTDI_IND_CHAINED_RECEIVE_DATAGRAM)Parameters->EventHandler;
      AddrFile->ChainedReceiveDatagramHandlerContext    = Parameters->EventContext;
      AddrFile->RegisteredChainedReceiveDatagramHandler = TRUE;
    }
    break;

  case TDI_EVENT_CHAINED_RECEIVE_EXPEDITED:
    if (Parameters->EventHandler == NULL) {
      AddrFile->ChainedReceiveExpeditedHandlerContext    = NULL;
      AddrFile->RegisteredChainedReceiveExpeditedHandler = FALSE;
    } else {
      AddrFile->ChainedReceiveExpeditedHandler =
        (PTDI_IND_CHAINED_RECEIVE_EXPEDITED)Parameters->EventHandler;
      AddrFile->ChainedReceiveExpeditedHandlerContext    = Parameters->EventContext;
      AddrFile->RegisteredChainedReceiveExpeditedHandler = TRUE;
    }
    break;

  default:
    TI_DbgPrint(MIN_TRACE, ("Unknown event type (0x%X).\n",
      Parameters->EventType));

    Status = STATUS_INVALID_PARAMETER;
  }

  UnlockObject(AddrFile);

  return Status;
}


NTSTATUS DispTdiSetInformation(
    PIRP Irp)
/*
 * FUNCTION: TDI_SET_INFORMATION handler
 * ARGUMENTS:
 *     Irp = Pointer to an I/O request packet
 * RETURNS:
 *     Status of operation
 */
{
    TI_DbgPrint(DEBUG_IRP, ("Called.\n"));

	return STATUS_NOT_IMPLEMENTED;
}


VOID DispTdiQueryInformationExComplete(
    PVOID Context,
    ULONG Status,
    UINT ByteCount)
/*
 * FUNCTION: Completes a TDI QueryInformationEx request
 * ARGUMENTS:
 *     Context   = Pointer to the IRP for the request
 *     Status    = TDI status of the request
 *     ByteCount = Number of bytes returned in output buffer
 *
 * dev-nt6-1: this dispatch path uses kernel-pool buffers and copies
 * to/from user space via SEH at completion time, instead of relying on
 * MmProbeAndLockPages which is broken in ReactOS for valid user
 * buffers. The dispatch saves user pointers in QueryContext->User*Buffer
 * and we copy back here.
 */
{
    PTI_QUERY_CONTEXT QueryContext;

    QueryContext = (PTI_QUERY_CONTEXT)Context;

    if (NT_SUCCESS(Status))
    {
        /* Write the resolved Context block back into the user input
         * buffer at offset FIELD_OFFSET(TCP_REQUEST_QUERY_INFORMATION_EX, Context). */
        if (QueryContext->UserInputBuffer)
        {
            _SEH2_TRY {
                RtlCopyMemory(
                    (PUCHAR)QueryContext->UserInputBuffer +
                        QueryContext->UserContextOffset,
                    &QueryContext->QueryInfo.Context,
                    CONTEXT_SIZE);
            } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                /* User buffer went away — keep going. */
            } _SEH2_END;
        }
        else if (QueryContext->InputMdl)
        {
            /* Legacy path: writeback via MDL (only used if the dispatch
             * didn't take the kernel-buffer path). */
            CopyBufferToBufferChain(
                QueryContext->InputMdl,
                FIELD_OFFSET(TCP_REQUEST_QUERY_INFORMATION_EX, Context),
                (PCHAR)&QueryContext->QueryInfo.Context,
                CONTEXT_SIZE);
        }

        /* Copy the kernel output buffer back to the user output buffer. */
        if (QueryContext->KernelOutputBuffer && QueryContext->UserOutputBuffer)
        {
            ULONG CopyLen = (ByteCount < QueryContext->UserOutputLength)
                ? ByteCount
                : QueryContext->UserOutputLength;
            _SEH2_TRY {
                RtlCopyMemory(QueryContext->UserOutputBuffer,
                              QueryContext->KernelOutputBuffer,
                              CopyLen);
            } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                /* User buffer went away — keep going. */
            } _SEH2_END;
        }
    }

    /* Free MDLs (built via MmBuildMdlForNonPagedPool, no MmUnlockPages
     * needed because we never locked). */
    if (QueryContext->InputMdl)
        IoFreeMdl(QueryContext->InputMdl);
    if (QueryContext->OutputMdl)
        IoFreeMdl(QueryContext->OutputMdl);

    /* Free kernel-pool copy buffers. */
    if (QueryContext->KernelInputBuffer)
        ExFreePoolWithTag(QueryContext->KernelInputBuffer, QUERY_CONTEXT_TAG);
    if (QueryContext->KernelOutputBuffer)
        ExFreePoolWithTag(QueryContext->KernelOutputBuffer, QUERY_CONTEXT_TAG);

    QueryContext->Irp->IoStatus.Information = ByteCount;
    QueryContext->Irp->IoStatus.Status      = Status;

    ExFreePoolWithTag(QueryContext, QUERY_CONTEXT_TAG);
}


static NTSTATUS DispTdiCopyQueryRequest(
    PTI_QUERY_CONTEXT QueryContext,
    PVOID InputBuffer,
    ULONG RequestLength,
    ULONG ContextOffset)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY {
        RtlCopyMemory(QueryContext->KernelInputBuffer, InputBuffer, RequestLength);
    } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        Status = _SEH2_GetExceptionCode();
    } _SEH2_END;

    if (!NT_SUCCESS(Status))
        return Status;

    RtlCopyMemory(&QueryContext->QueryInfo.ID,
                  QueryContext->KernelInputBuffer,
                  sizeof(TDIObjectID));
    RtlCopyMemory(QueryContext->QueryInfo.Context,
                  (PUCHAR)QueryContext->KernelInputBuffer + ContextOffset,
                  CONTEXT_SIZE);
    RtlCopyMemory(QueryContext->KernelInputBuffer,
                  &QueryContext->QueryInfo,
                  sizeof(TCP_REQUEST_QUERY_INFORMATION_EX));
    QueryContext->UserContextOffset = ContextOffset;

    return Status;
}

NTSTATUS DispTdiQueryInformationEx(
    PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
/*
 * FUNCTION: TDI QueryInformationEx handler
 * ARGUMENTS:
 *     Irp   = Pointer to I/O request packet
 *     IrpSp = Pointer to current stack location of Irp
 * RETURNS:
 *     Status of operation
 */
{
    PTCP_REQUEST_QUERY_INFORMATION_EX InputBuffer;
    PTRANSPORT_CONTEXT TranContext;
    PTI_QUERY_CONTEXT QueryContext;
    PVOID OutputBuffer;
    TDI_REQUEST Request;
    UINT Size;
    UINT InputBufferLength;
    UINT OutputBufferLength;
    ULONG RequestLength;
    ULONG ContextOffset;
    BOOLEAN InputMdlLocked  = FALSE;
    BOOLEAN OutputMdlLocked = FALSE;
    PMDL InputMdl           = NULL;
    PMDL OutputMdl          = NULL;
    NTSTATUS Status         = STATUS_SUCCESS;

    TranContext = (PTRANSPORT_CONTEXT)IrpSp->FileObject->FsContext;

    switch ((ULONG_PTR)IrpSp->FileObject->FsContext2) {
    case TDI_TRANSPORT_ADDRESS_FILE:
        Request.Handle.AddressHandle = TranContext->Handle.AddressHandle;
        break;

    case TDI_CONNECTION_FILE:
        Request.Handle.ConnectionContext = TranContext->Handle.ConnectionContext;
        break;

    case TDI_CONTROL_CHANNEL_FILE:
        Request.Handle.ControlChannel = TranContext->Handle.ControlChannel;
        break;

    default:
        return STATUS_INVALID_PARAMETER;
    }

    InputBufferLength  = IrpSp->Parameters.DeviceIoControl.InputBufferLength;
    OutputBufferLength = IrpSp->Parameters.DeviceIoControl.OutputBufferLength;

    RequestLength = sizeof(TCP_REQUEST_QUERY_INFORMATION_EX);
    ContextOffset = FIELD_OFFSET(TCP_REQUEST_QUERY_INFORMATION_EX, Context);
#ifdef _WIN64
    if (IoIs32bitProcess(Irp))
    {
        RequestLength = sizeof(TCP_REQUEST_QUERY_INFORMATION_EX32);
        ContextOffset = FIELD_OFFSET(TCP_REQUEST_QUERY_INFORMATION_EX32, Context);
    }
#endif

    /* Validate parameters */
    if ((InputBufferLength == RequestLength) &&
        (OutputBufferLength != 0)) {

        InputBuffer = (PTCP_REQUEST_QUERY_INFORMATION_EX)
            IrpSp->Parameters.DeviceIoControl.Type3InputBuffer;
        OutputBuffer = Irp->UserBuffer;

        QueryContext = ExAllocatePoolWithTag(NonPagedPool, sizeof(TI_QUERY_CONTEXT), QUERY_CONTEXT_TAG);
        if (QueryContext) {
            RtlZeroMemory(QueryContext, sizeof(*QueryContext));

            /* Allocate kernel-pool buffers and SEH-copy the input from
             * user space. Bypass MmProbeAndLockPages entirely since
             * ReactOS's implementation faults on valid user pointers. */
            QueryContext->KernelInputBuffer = ExAllocatePoolWithTag(
                NonPagedPool,
                sizeof(TCP_REQUEST_QUERY_INFORMATION_EX),
                QUERY_CONTEXT_TAG);
            QueryContext->KernelOutputBuffer = ExAllocatePoolWithTag(
                NonPagedPool, OutputBufferLength, QUERY_CONTEXT_TAG);

            if (!QueryContext->KernelInputBuffer || !QueryContext->KernelOutputBuffer)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto fetch_cleanup;
            }

            Status = DispTdiCopyQueryRequest(QueryContext, InputBuffer, RequestLength, ContextOffset);
            if (!NT_SUCCESS(Status))
                goto fetch_cleanup;

            /* Build MDLs that wrap the KERNEL-pool buffers. These are
             * always valid in any process context, so the legacy
             * CopyBufferToBufferChain calls in InfoTdi* work without
             * touching user memory. */
            InputMdl = IoAllocateMdl(QueryContext->KernelInputBuffer,
                sizeof(TCP_REQUEST_QUERY_INFORMATION_EX), FALSE, FALSE, NULL);
            OutputMdl = IoAllocateMdl(QueryContext->KernelOutputBuffer,
                OutputBufferLength, FALSE, FALSE, NULL);

            if (!InputMdl || !OutputMdl)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto fetch_cleanup;
            }

            MmBuildMdlForNonPagedPool(InputMdl);
            MmBuildMdlForNonPagedPool(OutputMdl);
            InputMdlLocked = TRUE;    /* not locked, but treated as such for cleanup */
            OutputMdlLocked = TRUE;

            /* Save the original user pointers so completion can copy back. */
            QueryContext->UserInputBuffer  = InputBuffer;
            QueryContext->UserOutputBuffer = OutputBuffer;
            QueryContext->UserOutputLength = OutputBufferLength;

        fetch_cleanup:
            ;

            if (NT_SUCCESS(Status)) {
                Size = MmGetMdlByteCount(OutputMdl);

                QueryContext->Irp       = Irp;
                QueryContext->InputMdl  = InputMdl;
                QueryContext->OutputMdl = OutputMdl;

                Request.RequestNotifyObject = DispTdiQueryInformationExComplete;
                Request.RequestContext      = QueryContext;
                Status = InfoTdiQueryInformationEx(&Request,
                    &QueryContext->QueryInfo.ID, OutputMdl,
                    &Size, &QueryContext->QueryInfo.Context);
                DispTdiQueryInformationExComplete(QueryContext, Status, Size);

                TI_DbgPrint(MAX_TRACE, ("Leaving. Status = (0x%X)\n", Status));

                return Status;
            }

            /* An error occurred if we get here */

            if (InputMdl) {
                if (InputMdlLocked)
                    MmUnlockPages(InputMdl);
                IoFreeMdl(InputMdl);
            }

            if (OutputMdl) {
                if (OutputMdlLocked)
                    MmUnlockPages(OutputMdl);
                IoFreeMdl(OutputMdl);
            }

            if (QueryContext->KernelInputBuffer)
                ExFreePoolWithTag(QueryContext->KernelInputBuffer, QUERY_CONTEXT_TAG);
            if (QueryContext->KernelOutputBuffer)
                ExFreePoolWithTag(QueryContext->KernelOutputBuffer, QUERY_CONTEXT_TAG);

            ExFreePoolWithTag(QueryContext, QUERY_CONTEXT_TAG);
        } else
            Status = STATUS_INSUFFICIENT_RESOURCES;
    } else Status = STATUS_INVALID_PARAMETER;

    TI_DbgPrint(MIN_TRACE, ("Leaving. Status = (0x%X)\n", Status));

    return Status;
}


NTSTATUS DispTdiSetInformationEx(
    PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
/*
 * FUNCTION: TDI SetInformationEx handler
 * ARGUMENTS:
 *     Irp   = Pointer to I/O request packet
 *     IrpSp = Pointer to current stack location of Irp
 * RETURNS:
 *     Status of operation
 */
{
    PTRANSPORT_CONTEXT TranContext;
    PTCP_REQUEST_SET_INFORMATION_EX Info;
    TDI_REQUEST Request;
    TDI_STATUS Status;

    TI_DbgPrint(DEBUG_IRP, ("Called.\n"));

    TranContext = (PTRANSPORT_CONTEXT)IrpSp->FileObject->FsContext;
    Info        = (PTCP_REQUEST_SET_INFORMATION_EX)Irp->AssociatedIrp.SystemBuffer;

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < FIELD_OFFSET(TCP_REQUEST_SET_INFORMATION_EX, Buffer) ||
        Info->BufferSize > IrpSp->Parameters.DeviceIoControl.InputBufferLength - FIELD_OFFSET(TCP_REQUEST_SET_INFORMATION_EX, Buffer))
    {
        return STATUS_INVALID_PARAMETER;
    }

    switch ((ULONG_PTR)IrpSp->FileObject->FsContext2) {
    case TDI_TRANSPORT_ADDRESS_FILE:
        Request.Handle.AddressHandle = TranContext->Handle.AddressHandle;
        break;

    case TDI_CONNECTION_FILE:
        Request.Handle.ConnectionContext = TranContext->Handle.ConnectionContext;
        break;

    case TDI_CONTROL_CHANNEL_FILE:
        Request.Handle.ControlChannel = TranContext->Handle.ControlChannel;
        break;

    default:
        Irp->IoStatus.Status      = STATUS_INVALID_PARAMETER;
        Irp->IoStatus.Information = 0;

        TI_DbgPrint(DEBUG_IRP, ("Completing IRP at (0x%X).\n", Irp));

        return Irp->IoStatus.Status;
    }

    Request.RequestNotifyObject = NULL;
    Request.RequestContext      = NULL;

    if (Irp->RequestorMode != KernelMode && Info->ID.toi_class == INFO_CLASS_PROTOCOL &&
        (Info->ID.toi_id == AO_OPTION_QOS_DSCP || Info->ID.toi_id == AO_OPTION_UDP_RECEIVE_WINDOW) &&
        (Info->ID.toi_type == INFO_TYPE_ADDRESS_OBJECT || Info->ID.toi_type == INFO_TYPE_CONNECTION))
    {
        return STATUS_ACCESS_DENIED;
    }

    if ((ULONG_PTR)IrpSp->FileObject->FsContext2 == TDI_TRANSPORT_ADDRESS_FILE &&
        Info->ID.toi_class == INFO_CLASS_PROTOCOL)
    {
        if (Info->ID.toi_type == INFO_TYPE_ADDRESS_OBJECT)
            return SetAddressFileInfo(&Info->ID, Request.Handle.AddressHandle, &Info->Buffer, Info->BufferSize);

        if (Info->ID.toi_type == INFO_TYPE_CONNECTION)
            return SetConnectionInfo(&Info->ID, Request.Handle.AddressHandle, &Info->Buffer, Info->BufferSize);
    }

    if ((ULONG_PTR)IrpSp->FileObject->FsContext2 == TDI_CONNECTION_FILE &&
        Info->ID.toi_class == INFO_CLASS_PROTOCOL &&
        Info->ID.toi_type == INFO_TYPE_CONNECTION)
    {
        return SetConnectionEndpointInfo(&Info->ID, Request.Handle.ConnectionContext, &Info->Buffer, Info->BufferSize);
    }

    if (Irp->RequestorMode == UserMode &&
        (ULONG_PTR)IrpSp->FileObject->FsContext2 != TDI_CONTROL_CHANNEL_FILE)
    {
        return STATUS_ACCESS_DENIED;
    }

    Status = InfoTdiSetInformationEx(&Request, &Info->ID,
            &Info->Buffer, Info->BufferSize);

    return Status;
}

NTSTATUS DispTdiSetIPAddress( PIRP Irp, PIO_STACK_LOCATION IrpSp ) {
    NTSTATUS Status = STATUS_OBJECT_NAME_NOT_FOUND;
    KIRQL OldIrql;
    PIP_SET_ADDRESS IpAddrChange =
        (PIP_SET_ADDRESS)Irp->AssociatedIrp.SystemBuffer;
    PIP_INTERFACE TargetIF = NULL;
    ULONG Context, Instance;
    IF_LIST_ITER(IF);

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP_SET_ADDRESS) ||
        IrpSp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(IP_SET_ADDRESS)) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        return STATUS_INVALID_PARAMETER;
    }

    TI_DbgPrint(MID_TRACE,("Setting IP Address for adapter %d\n",
			   IpAddrChange->NteIndex));
    TcpipAcquireSpinLock(&InterfaceListLock, &OldIrql);
    ForEachInterface(IF) {
	TI_DbgPrint(MID_TRACE,("Looking at adapter %d\n", IF->Index));

        if( IF->Index == IpAddrChange->NteIndex ) {
            if (IPReferenceInterface(IF))
                TargetIF = IF;
            break;
        }
    } EndFor(IF);
    TcpipReleaseSpinLock(&InterfaceListLock, OldIrql);

    if (TargetIF) {
        Status = IPAddInterfaceAddress(TargetIF,
                                       IpAddrChange->Address,
                                       IpAddrChange->Netmask,
                                       &Context,
                                       &Instance);
        if (NT_SUCCESS(Status)) {
            IpAddrChange->NteIndex = Context;
            IpAddrChange->Address = Instance;
            Irp->IoStatus.Information = sizeof(IP_SET_ADDRESS);
        }
        IPDereferenceInterface(TargetIF);
    }

    Irp->IoStatus.Status = Status;
    return Status;
}

NTSTATUS DispTdiDeleteIPAddress( PIRP Irp, PIO_STACK_LOCATION IrpSp ) {
    NTSTATUS Status;

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(ULONG))
        Status = STATUS_INVALID_PARAMETER;
    else
        Status = IPDeleteInterfaceAddress(*(PULONG)Irp->AssociatedIrp.SystemBuffer);

    Irp->IoStatus.Status = Status;
    return Status;
}

NTSTATUS DispTdiGetBestSource( PIRP Irp, PIO_STACK_LOCATION IrpSp ) {
    PIP_BEST_SOURCE Request = Irp->AssociatedIrp.SystemBuffer;
    PNEIGHBOR_CACHE_ENTRY NCE = NULL;
    PIP_INTERFACE Interface = NULL;
    IP_ADDRESS Destination, Source;
    NTSTATUS Status;
    KIRQL OldIrql;
    IF_LIST_ITER(IF);

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(IP_BEST_SOURCE) ||
        IrpSp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(IP_BEST_SOURCE)) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        return STATUS_INVALID_PARAMETER;
    }

    AddrInitIPv4(&Destination, Request->Destination);

    if (Request->InterfaceIndex) {
        TcpipAcquireSpinLock(&InterfaceListLock, &OldIrql);
        ForEachInterface(IF) {
            if (IF->Index == Request->InterfaceIndex) {
                if (IPReferenceInterface(IF))
                    Interface = IF;
                break;
            }
        } EndFor(IF);
        TcpipReleaseSpinLock(&InterfaceListLock, OldIrql);

        if (Interface) {
            NCE = RouteGetRouteOnInterface(&Destination, Interface);
            IPDereferenceInterface(Interface);
        }
    } else {
        NCE = RouteGetRouteToDestination(&Destination);
    }

    if (NCE) {
        GetInterfaceSourceAddress(NCE->Interface, &Destination, &NCE->Address, &Source);
        Request->InterfaceIndex = NCE->Interface->Index;
        Request->Source = Source.Address.IPv4Address;
        Request->NextHop = NCE->Address.Address.IPv4Address;
        NBDereferenceNeighbor(NCE);
        Irp->IoStatus.Information = sizeof(IP_BEST_SOURCE);
        Status = STATUS_SUCCESS;
    } else {
        Status = STATUS_NETWORK_UNREACHABLE;
    }

    Irp->IoStatus.Status = Status;
    return Status;
}

VOID NTAPI
WaitForHwAddress ( PDEVICE_OBJECT DeviceObject, PVOID Context) {
    PQUERY_HW_WORK_ITEM WorkItem = (PQUERY_HW_WORK_ITEM)Context;
    LARGE_INTEGER Now;
    LARGE_INTEGER Wait;
    IP_ADDRESS Remote;
    PIRP Irp;
    PNEIGHBOR_CACHE_ENTRY NCE = NULL;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    ULONG Requests = 1;
    UCHAR Mac[sizeof(NCE->LinkAddress)];

    IoFreeWorkItem(WorkItem->WorkItem);
    Irp = WorkItem->Irp;
    AddrInitIPv4(&Remote, WorkItem->RemoteIP);
    KeQuerySystemTime(&Now);
    while (Now.QuadPart - WorkItem->StartTime.QuadPart < 3 * 10000 * 1000 && !Irp->Cancel) {
        NCE = NBLocateNeighbor(&Remote, WorkItem->Interface);
        if (NCE && NBCopyLinkAddress(NCE, Mac)) {
            break;
        }

        if ((Now.QuadPart - WorkItem->StartTime.QuadPart) / (10000 * 1000) >= Requests) {
            ARPTransmit(&Remote, NULL, WorkItem->Interface);
            Requests++;
        }

        if (NCE)
            NBDereferenceNeighbor(NCE);
        NCE = NULL;
        Wait.QuadPart = -10000;
        KeDelayExecutionThread(KernelMode, FALSE, &Wait);
        KeQuerySystemTime(&Now);
    }

    if (NCE) {
        PVOID OutputBuffer;

        if (NCE->LinkAddressLength > WorkItem->IrpSp->Parameters.DeviceIoControl.OutputBufferLength) {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        } else {
            OutputBuffer = Irp->AssociatedIrp.SystemBuffer;
            RtlCopyMemory(OutputBuffer, Mac, NCE->LinkAddressLength);
            Irp->IoStatus.Information = NCE->LinkAddressLength;
            Status = STATUS_SUCCESS;
        }
        NBDereferenceNeighbor(NCE);
    }

    IPDereferenceInterface(WorkItem->Interface);
    ExFreePoolWithTag(WorkItem, QUERY_CONTEXT_TAG);
    if (Irp->Flags & IRP_SYNCHRONOUS_API) {
        Irp->IoStatus.Status = Status;
    } else {
        IRPFinish(Irp, Status);
    }
}

NTSTATUS DispTdiQueryIpHwAddress( PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp ) {
    NTSTATUS Status;
    PULONG IPs;
    IP_ADDRESS Remote, Local;
    PNEIGHBOR_CACHE_ENTRY NCE;
    PIP_INTERFACE Interface;
    PQUERY_HW_WORK_ITEM WorkItem;

    NCE = NULL;
    Interface = NULL;
    WorkItem = NULL;
    Irp->IoStatus.Information = 0;

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < 2 * sizeof(ULONG) ||
        IrpSp->Parameters.DeviceIoControl.OutputBufferLength == 0) {
        Status = STATUS_INVALID_BUFFER_SIZE;
        goto Exit;
    }

    IPs = (PULONG)Irp->AssociatedIrp.SystemBuffer;
    AddrInitIPv4(&Remote, IPs[0]);
    AddrInitIPv4(&Local, IPs[1]);

    if (AddrIsUnspecified(&Remote)) {
        Status = STATUS_UNSUCCESSFUL;
        goto Exit;
    }

    Interface = AddrLocateInterface(&Remote);
    if (Interface) {
        PVOID OutputBuffer;

        if (Interface->AddressLength > IrpSp->Parameters.DeviceIoControl.OutputBufferLength) {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Exit;
        }

        OutputBuffer = Irp->AssociatedIrp.SystemBuffer;
        RtlCopyMemory(OutputBuffer, Interface->Address, Interface->AddressLength);
        Irp->IoStatus.Information = Interface->AddressLength;
        Status = STATUS_SUCCESS;
        goto Exit;
    }

    if (AddrIsUnspecified(&Local)) {
        NCE = RouteGetRouteToDestination(&Remote);
        if (NCE == NULL) {
            Status = STATUS_NETWORK_UNREACHABLE;
            goto Exit;
        }

        Interface = NCE->Interface;
        if (!IPReferenceInterface(Interface)) {
            NBDereferenceNeighbor(NCE);
            NCE = NULL;
            Status = STATUS_NETWORK_UNREACHABLE;
            goto Exit;
        }
        NBDereferenceNeighbor(NCE);
        NCE = NULL;
    }
    else {
        Interface = AddrLocateInterface(&Local);
        if (Interface == NULL) {
            Interface = GetDefaultInterface();
            if (Interface == NULL) {
                Status = STATUS_NETWORK_UNREACHABLE;
                goto Exit;
            }
        }
    }

    WorkItem = ExAllocatePoolWithTag(PagedPool, sizeof(QUERY_HW_WORK_ITEM), QUERY_CONTEXT_TAG);
    if (WorkItem == NULL) {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Exit;
    }

    WorkItem->WorkItem = IoAllocateWorkItem(DeviceObject);
    if (WorkItem->WorkItem == NULL) {
        ExFreePoolWithTag(WorkItem, QUERY_CONTEXT_TAG);
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Exit;
    }

    WorkItem->Irp = Irp;
    WorkItem->IrpSp = IrpSp;
    WorkItem->Interface = Interface;
    WorkItem->RemoteIP = IPs[0];
    KeQuerySystemTime(&WorkItem->StartTime);

    NCE = NBLocateNeighbor(&Remote, Interface);
    if (NCE != NULL) {
        if (NCE->LinkAddressLength > IrpSp->Parameters.DeviceIoControl.OutputBufferLength) {
            NBDereferenceNeighbor(NCE);
            NCE = NULL;
            IoFreeWorkItem(WorkItem->WorkItem);
            ExFreePoolWithTag(WorkItem, QUERY_CONTEXT_TAG);
            Status = STATUS_INVALID_BUFFER_SIZE;
            goto Exit;
        }

        NBUpdateNeighbor(NCE, NULL, NUD_INCOMPLETE);
        NBDereferenceNeighbor(NCE);
        NCE = NULL;
    }

    if (!ARPTransmit(&Remote, NULL, Interface)) {
        IoFreeWorkItem(WorkItem->WorkItem);
        ExFreePoolWithTag(WorkItem, QUERY_CONTEXT_TAG);
        Status = STATUS_UNSUCCESSFUL;
        goto Exit;
    }

    Interface = NULL;

    if (Irp->Flags & IRP_SYNCHRONOUS_API) {
        WaitForHwAddress(DeviceObject, WorkItem);
        Status = Irp->IoStatus.Status;
    } else {
        IoMarkIrpPending(Irp);
        IoQueueWorkItem(WorkItem->WorkItem, WaitForHwAddress, DelayedWorkQueue, WorkItem);
        Status = STATUS_PENDING;
    }

Exit:
    if (NCE)
        NBDereferenceNeighbor(NCE);
    if (Interface)
        IPDereferenceInterface(Interface);
    return Status;
}

/* EOF */
