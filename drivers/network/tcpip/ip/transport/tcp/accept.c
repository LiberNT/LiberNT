/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS TCP/IP protocol driver
 * FILE:        transport/tcp/accept.c
 * PURPOSE:     Transmission Control Protocol Listen/Accept code
 * PROGRAMMERS: Art Yerkes (arty@users.sf.net)
 * REVISIONS:
 *   arty 12/21/2004 Created
 */

#include "precomp.h"

#include <lwip_glue/lwip_glue.h>

extern NPAGED_LOOKASIDE_LIST TdiBucketLookasideList;

NTSTATUS TCPCheckPeerForAccept(PVOID Context,
                               PTDI_REQUEST_KERNEL Request)
{
    struct tcp_pcb *newpcb = (struct tcp_pcb*)Context;
    NTSTATUS Status;
    PTDI_CONNECTION_INFORMATION WhoIsConnecting;
    ip_addr_t ipaddr;
    IP_ADDRESS Address;
    u16_t Port;

    if (Request->RequestFlags & TDI_QUERY_ACCEPT)
        DbgPrint("TDI_QUERY_ACCEPT NOT SUPPORTED!!!\n");

    WhoIsConnecting = (PTDI_CONNECTION_INFORMATION)Request->ReturnConnectionInformation;

    Status = TCPTranslateError(LibTCPGetPeerName(newpcb, &ipaddr, &Port));
    if (!NT_SUCCESS(Status))
        return Status;

    LibIPAddressFromLwip(&ipaddr, &Address);
    if (((PTRANSPORT_ADDRESS)WhoIsConnecting->RemoteAddress)->Address[0].AddressType == TDI_ADDRESS_TYPE_IP6)
        TCPMapToDualStack(&Address);
    return AddrBuildTransportAddress(&Address, WH2N(Port),
                                     (PTRANSPORT_ADDRESS)WhoIsConnecting->RemoteAddress,
                                     WhoIsConnecting->RemoteAddressLength);
}

static BOOLEAN TCPAuthorizeListen(PADDRESS_FILE AddrFile, ULONG64 EndpointId, HANDLE ProcessId)
{
    WFP_SHIM_ENDPOINT Endpoint;

    if (AddrFile->Address.Type == IP_ADDRESS_V6)
        return TRUE;

    RtlZeroMemory(&Endpoint, sizeof(Endpoint));
    Endpoint.EndpointId = EndpointId;
    Endpoint.WildcardAddress = AddrIsUnspecified(&AddrFile->Address);
    Endpoint.Protocol = IPPROTO_TCP;
    Endpoint.LocalAddress = DN2H(AddrFile->Address.Address.IPv4Address);
    Endpoint.LocalPort = WN2H(AddrFile->Port);
    Endpoint.InterfaceType = (Endpoint.LocalAddress >> 24) == 127 ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    Endpoint.ProcessId = ProcessId;

    return WfpShimAuthorizeListen(&Endpoint);
}

/* This listen is on a socket we keep as internal.  That socket has the same
 * lifetime as the address file */
static NTSTATUS TCPListen(PCONNECTION_ENDPOINT Connection, UINT Backlog, HANDLE ProcessId)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ip_addr_t AddressToBind;
    USHORT LocalPort;

    ASSERT(Connection);

    LockObject(Connection);

    ASSERT_KM_POINTER(Connection->AddressFile);

    TI_DbgPrint(DEBUG_TCP,("[IP, TCPListen] Called\n"));

    TI_DbgPrint(DEBUG_TCP, ("Connection->SocketContext %x\n",
        Connection->SocketContext));

    LibIPAddressToLwip(&Connection->AddressFile->Address, &AddressToBind);
    if (Connection->AddressFile->DualStack)
        ip_addr_copy(AddressToBind, *IP_ANY_TYPE);

    Status = TCPTranslateError(LibTCPBind(Connection,
                                          &AddressToBind,
                                          Connection->AddressFile->Port));

    if (NT_SUCCESS(Status))
    {
        /* Check if we had an unspecified port */
        if (!Connection->AddressFile->Port)
        {
            /* We did, so we need to copy back the port */
            Status = TCPGetSockPort(Connection, &LocalPort);
            if (NT_SUCCESS(Status))
            {
                /* Allocate the port in the port bitmap */
                UINT AllocatedPort = TCPAllocatePortForAddress(&Connection->AddressFile->Address, LocalPort);
                /* This should never fail unless all ports are in use */
                if (AllocatedPort == (UINT) -1)
                {
                    DbgPrint("ERR: No more ports available.\n");
                    UnlockObject(Connection);
                    return STATUS_TOO_MANY_ADDRESSES;
                }
                Connection->AddressFile->Port = AllocatedPort;
            }
        }
    }

    if (NT_SUCCESS(Status) && !TCPAuthorizeListen(Connection->AddressFile, Connection->WfpEndpointId, ProcessId))
        Status = STATUS_ACCESS_DENIED;

    if (NT_SUCCESS(Status))
    {
        Status = TCPTranslateError(LibTCPListen(Connection, Backlog));
    }

    UnlockObject(Connection);

    TI_DbgPrint(DEBUG_TCP,("[IP, TCPListen] Leaving. Status = %x\n", Status));

    return Status;
}

NTSTATUS
TCPGetListener(PADDRESS_FILE AddressFile, TCP_LISTENER_REQUEST Request, PCONNECTION_ENDPOINT *Result)
{
    PCONNECTION_ENDPOINT Listener;
    NTSTATUS Status = STATUS_SUCCESS;

    *Result = NULL;
    KeWaitForSingleObject(&AddressFile->ListenerCreation, Executive, KernelMode, FALSE, NULL);
    LockObject(AddressFile);
    Listener = AddressFile->Listener;
    if (Listener != NULL)
    {
        if (Request == TcpListenerForAccept ||
            (Request == TcpListenerForSharedBind && AddressFile->ListenerAllowsReuse))
        {
            ReferenceObject(Listener);
        }
        else
        {
            Status = STATUS_SHARING_VIOLATION;
        }
    }
    UnlockObject(AddressFile);

    if (Listener != NULL)
    {
        KeReleaseMutex(&AddressFile->ListenerCreation, FALSE);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Request == TcpListenerForSharedBind &&
            !TCPAuthorizeListen(AddressFile, Listener->WfpEndpointId, PsGetCurrentProcessId()))
        {
            DereferenceObject(Listener);
            return STATUS_ACCESS_DENIED;
        }
        *Result = Listener;
        return STATUS_SUCCESS;
    }

    Listener = TCPAllocateConnectionEndpoint(NULL);
    if (Listener == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    else
    {
        Status = TCPSocket(Listener, AddressFile->Family, SOCK_STREAM, AddressFile->Protocol);
        if (NT_SUCCESS(Status))
        {
            LockObject(AddressFile);
            ReferenceObject(AddressFile);
            Listener->AddressFile = AddressFile;
            ReferenceObject(Listener);
            AddressFile->ListenerAllowsReuse = (Request == TcpListenerForSharedBind);
            AddressFile->Listener = Listener;
            UnlockObject(AddressFile);

            ReferenceObject(Listener);
            Status = TCPListen(Listener, 1024, Request == TcpListenerForAccept ?
                               AddressFile->ProcessId : PsGetCurrentProcessId());
            if (!NT_SUCCESS(Status))
                TCPClose(Listener);
        }
        if (!NT_SUCCESS(Status))
            DereferenceObject(Listener);
    }
    if (NT_SUCCESS(Status))
        *Result = Listener;
    KeReleaseMutex(&AddressFile->ListenerCreation, FALSE);
    return Status;
}

BOOLEAN TCPAbortListenForSocket
(   PCONNECTION_ENDPOINT Listener,
    PCONNECTION_ENDPOINT Connection)
{
    PLIST_ENTRY ListEntry;
    PTDI_BUCKET Bucket;
    BOOLEAN Found = FALSE;

    LockObject(Listener);

    ListEntry = Listener->ListenRequest.Flink;
    while (ListEntry != &Listener->ListenRequest)
    {
        Bucket = CONTAINING_RECORD(ListEntry, TDI_BUCKET, Entry);

        if (Bucket->AssociatedEndpoint == Connection)
        {
            DereferenceObject(Bucket->AssociatedEndpoint);
            RemoveEntryList( &Bucket->Entry );
            ExFreeToNPagedLookasideList(&TdiBucketLookasideList, Bucket);
            Found = TRUE;
            break;
        }

        ListEntry = ListEntry->Flink;
    }

    UnlockObject(Listener);

    return Found;
}

NTSTATUS TCPAccept ( PTDI_REQUEST Request,
                     PCONNECTION_ENDPOINT Listener,
                     PCONNECTION_ENDPOINT Connection,
                     PTCP_COMPLETION_ROUTINE Complete,
                     PVOID Context,
                     PCONNECTION_ENDPOINT *DrainListener )
{
    NTSTATUS Status;
    PTDI_BUCKET Bucket;

    *DrainListener = NULL;

    LockObject(Listener);

    Bucket = ExAllocateFromNPagedLookasideList(&TdiBucketLookasideList);

    if (Bucket)
    {
        Bucket->AssociatedEndpoint = Connection;
        ReferenceObject(Bucket->AssociatedEndpoint);

        Bucket->Request.RequestNotifyObject = Complete;
        Bucket->Request.RequestContext = Context;
        InsertTailList( &Listener->ListenRequest, &Bucket->Entry );
        if (!IsListEmpty(&Listener->PendingAccepts))
        {
            ReferenceObject(Listener);
            *DrainListener = Listener;
        }
        Status = STATUS_PENDING;
    }
    else
        Status = STATUS_NO_MEMORY;

    UnlockObject(Listener);

    return Status;
}

VOID TCPDrainPendingAccept( PCONNECTION_ENDPOINT Listener )
{
    LibTCPDrainPendingAccept(Listener);
    DereferenceObject(Listener);
}
