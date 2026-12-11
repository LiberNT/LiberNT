/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS TCP/IP protocol driver
 * FILE:        tcpip/fileobjs.c
 * PURPOSE:     Routines for handling file objects
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 * REVISIONS:
 *   CSH 01/08-2000 Created
 */

#include "precomp.h"

#include <datagram.h>

/* FIXME: including pstypes.h without ntifs fails */
#include <ntifs.h>
#include <ndk/pstypes.h>

/* Uncomment for logging of connections and address files every 10 seconds */
//#define LOG_OBJECTS

/* List of all address file objects managed by this driver */
LIST_ENTRY AddressFileListHead;
KSPIN_LOCK AddressFileListLock;

/* List of all connection endpoint file objects managed by this driver */
LIST_ENTRY ConnectionEndpointListHead;
KSPIN_LOCK ConnectionEndpointListLock;
LONG64 NextWfpEndpointId;

/*
 * FUNCTION: Takes a reference on an address file that is still live
 * ARGUMENTS:
 *     AddrFile = Address file found on the global list
 * RETURNS:
 *     TRUE if a reference was taken, FALSE if the object is being freed
 * NOTES:
 *     The caller must hold AddressFileListLock to keep the object allocated.
 *     The last dereference of an address file runs AddrFileFree, which only
 *     then takes AddressFileListLock to unlink it. Until that happens the
 *     object is still on the list with a zero count, so a search holding the
 *     lock can reach it. Adopting it there would resurrect an object whose
 *     Free routine is already running. Take the reference only while the
 *     count is non-zero so such an entry is skipped instead.
 */
static BOOLEAN AddrFileReferenceLive(
    PADDRESS_FILE AddrFile)
{
    LONG Current, Previous;

    Current = AddrFile->RefCount;
    while (Current != 0)
    {
        Previous = InterlockedCompareExchange(&AddrFile->RefCount,
                                              Current + 1,
                                              Current);
        if (Previous == Current)
            return TRUE;
        Current = Previous;
    }

    return FALSE;
}

/*
 * FUNCTION: Advances a list entry to the next address file that is still live
 * NOTES:
 *     Requires AddressFileListLock; returns a referenced entry or the list head.
 */
static PLIST_ENTRY AddrFileNextLive(
    PLIST_ENTRY Entry)
{
    while (Entry != &AddressFileListHead &&
           !AddrFileReferenceLive(CONTAINING_RECORD(Entry, ADDRESS_FILE, ListEntry)))
    {
        Entry = Entry->Flink;
    }

    return Entry;
}

BOOLEAN AddrFileReferenceByPointer(
    PADDRESS_FILE AddrFile)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    BOOLEAN Live = FALSE;

    TcpipAcquireSpinLock(&AddressFileListLock, &OldIrql);

    for (Entry = AddressFileListHead.Flink;
         Entry != &AddressFileListHead;
         Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, ADDRESS_FILE, ListEntry) == AddrFile)
        {
            Live = AddrFileReferenceLive(AddrFile);
            break;
        }
    }

    TcpipReleaseSpinLock(&AddressFileListLock, OldIrql);

    return Live;
}

/*
 * FUNCTION: Searches through address file entries to find the first match
 * ARGUMENTS:
 *     Address       = IP address
 *     Port          = Port number
 *     Protocol      = Protocol number
 *     SearchContext = Pointer to search context
 * RETURNS:
 *     Pointer to referenced address file, NULL if none was found
 */
PADDRESS_FILE AddrSearchFirst(
    PIP_ADDRESS Address,
    USHORT Port,
    USHORT Protocol,
    PAF_SEARCH SearchContext)
{
    KIRQL OldIrql;

    SearchContext->Address  = Address;
    SearchContext->Port     = Port;
    SearchContext->Protocol = Protocol;

    TcpipAcquireSpinLock(&AddressFileListLock, &OldIrql);

    /* AddrFileNextLive takes the reference that pins this entry. */
    SearchContext->Next = AddrFileNextLive(AddressFileListHead.Flink);

    TcpipReleaseSpinLock(&AddressFileListLock, OldIrql);

    return AddrSearchNext(SearchContext);
}

BOOLEAN AddrIsBroadcastMatch(
    PIP_ADDRESS UnicastAddress,
    PIP_ADDRESS BroadcastAddress ) {
    KIRQL OldIrql;
    BOOLEAN Match = FALSE;
    PLIST_ENTRY Entry;
    IF_LIST_ITER(IF);

    if (BroadcastAddress->Type != IP_ADDRESS_V4 || UnicastAddress->Type != IP_ADDRESS_V4)
        return FALSE;

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);

    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink) {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->Unicast.Type != IP_ADDRESS_V4 || Nte->Broadcast.Type != IP_ADDRESS_V4)
            continue;

        if ((AddrIsUnspecified(UnicastAddress) ||
             AddrIsEqual(&Nte->Unicast, UnicastAddress)) &&
            (AddrIsEqual(&Nte->Broadcast, BroadcastAddress))) {
            Match = TRUE;
            break;
        }
    }

    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    if (Match)
        return TRUE;

    TcpipAcquireSpinLock(&InterfaceListLock, &OldIrql);

    ForEachInterface(IF) {
        if (IF->Unicast.Type != IP_ADDRESS_V4 || IF->Broadcast.Type != IP_ADDRESS_V4)
            continue;

        if ((AddrIsUnspecified(UnicastAddress) ||
             AddrIsEqual(&IF->Unicast, UnicastAddress)) &&
            (AddrIsEqual(&IF->Broadcast, BroadcastAddress))) {
            Match = TRUE;
            break;
        }
    } EndFor(IF);

    TcpipReleaseSpinLock(&InterfaceListLock, OldIrql);

    return Match;
}

BOOLEAN AddrReceiveMatch(
   PIP_ADDRESS LocalAddress,
   PIP_ADDRESS RemoteAddress)
{
   if (AddrIsEqual(LocalAddress, RemoteAddress))
   {
       /* Unicast address match */
       return TRUE;
   }

   if (AddrIsBroadcastMatch(LocalAddress, RemoteAddress))
   {
       /* Broadcast address match */
       return TRUE;
   }

   if (AddrIsUnspecified(LocalAddress))
   {
       /* Local address unspecified */
       return TRUE;
   }

   if (AddrIsUnspecified(RemoteAddress))
   {
       /* Remote address unspecified */
       return TRUE;
   }

   if (RemoteAddress->Type == IP_ADDRESS_V4 && LocalAddress->Type == IP_ADDRESS_V4 &&
       (DN2H(RemoteAddress->Address.IPv4Address) & 0xf0000000) == 0xe0000000)
   {
       return TRUE;
   }

   return FALSE;
}

BOOLEAN AddrFileReceiveMatch(
    PADDRESS_FILE AddrFile,
    PIP_ADDRESS RemoteAddress)
{
    IP_ADDRESS Mapped;

    if (AddrFile->Address.Type == RemoteAddress->Type)
        return AddrReceiveMatch(&AddrFile->Address, RemoteAddress);

    if (!AddrFile->DualStack || AddrFile->Address.Type != IP_ADDRESS_V6 ||
        RemoteAddress->Type != IP_ADDRESS_V4)
    {
        return FALSE;
    }

    if (AddrIsUnspecified(&AddrFile->Address))
        return TRUE;

    Mapped = *RemoteAddress;
    TCPMapToDualStack(&Mapped);
    return AddrIsEqual(&AddrFile->Address, &Mapped);
}

VOID
LogActiveObjects(VOID)
{
#ifdef LOG_OBJECTS
    PLIST_ENTRY CurrentEntry;
    KIRQL OldIrql;
    PADDRESS_FILE AddrFile;
    PCONNECTION_ENDPOINT Conn;

    DbgPrint("----------- TCP/IP Active Object Dump -------------\n");

    TcpipAcquireSpinLock(&AddressFileListLock, &OldIrql);

    CurrentEntry = AddressFileListHead.Flink;
    while (CurrentEntry != &AddressFileListHead)
    {
        AddrFile = CONTAINING_RECORD(CurrentEntry, ADDRESS_FILE, ListEntry);

        DbgPrint("Address File (%s, %d, %d) @ 0x%p | Ref count: %d | Sharers: %d\n",
                 A2S(&AddrFile->Address), WN2H(AddrFile->Port), AddrFile->Protocol,
                 AddrFile, AddrFile->RefCount, AddrFile->Sharers);
        DbgPrint("\tListener: ");
        if (AddrFile->Listener == NULL)
            DbgPrint("<None>\n");
        else
            DbgPrint("0x%p\n", AddrFile->Listener);
        DbgPrint("\tAssociated endpoints: ");
        if (AddrFile->Connection == NULL)
            DbgPrint("<None>\n");
        else
        {
            Conn = AddrFile->Connection;
            while (Conn)
            {
                DbgPrint("0x%p ", Conn);
                Conn = Conn->Next;
            }
            DbgPrint("\n");
        }

        CurrentEntry = CurrentEntry->Flink;
    }

    TcpipReleaseSpinLock(&AddressFileListLock, OldIrql);

    TcpipAcquireSpinLock(&ConnectionEndpointListLock, &OldIrql);

    CurrentEntry = ConnectionEndpointListHead.Flink;
    while (CurrentEntry != &ConnectionEndpointListHead)
    {
        Conn = CONTAINING_RECORD(CurrentEntry, CONNECTION_ENDPOINT, ListEntry);

        DbgPrint("Connection @ 0x%p | Ref count: %d\n", Conn, Conn->RefCount);
        DbgPrint("\tPCB: ");
        if (Conn->SocketContext == NULL)
            DbgPrint("<None>\n");
        else
        {
            DbgPrint("0x%p\n", Conn->SocketContext);
            LibTCPDumpPcb(Conn->SocketContext);
        }
        DbgPrint("\tPacket queue status: %s\n", IsListEmpty(&Conn->PacketQueue) ? "Empty" : "Not Empty");
        DbgPrint("\tRequest lists: Connect: %s | Recv: %s | Send: %s | Shutdown: %s | Listen: %s\n",
                 IsListEmpty(&Conn->ConnectRequest) ? "Empty" : "Not Empty",
                 IsListEmpty(&Conn->ReceiveRequest) ? "Empty" : "Not Empty",
                 IsListEmpty(&Conn->SendRequest) ? "Empty" : "Not Empty",
                 IsListEmpty(&Conn->ShutdownRequest) ? "Empty" : "Not Empty",
                 IsListEmpty(&Conn->ListenRequest) ? "Empty" : "Not Empty");
        DbgPrint("\tSend shutdown: %s\n", Conn->SendShutdown ? "Yes" : "No");
        DbgPrint("\tReceive shutdown: %s\n", Conn->ReceiveShutdown ? "Yes" : "No");
        if (Conn->ReceiveShutdown) DbgPrint("\tReceive shutdown status: 0x%x\n", Conn->ReceiveShutdownStatus);
        DbgPrint("\tClosing: %s\n", Conn->Closing ? "Yes" : "No");

        CurrentEntry = CurrentEntry->Flink;
    }

    TcpipReleaseSpinLock(&ConnectionEndpointListLock, OldIrql);

    DbgPrint("---------------------------------------------------\n");
#endif
}

static BOOLEAN AddrAdoptSharer(
    PADDRESS_FILE Sharer,
    USHORT Protocol)
{
    if (Protocol == IPPROTO_UDP)
        return AddrFileReferenceLive(Sharer);

    ASSERT(Sharer->Sharers != 0);
    InterlockedIncrement(&Sharer->Sharers);
    return TRUE;
}

static BOOLEAN AddrHoldsIPv4Port(
    PADDRESS_FILE AddrFile)
{
    return AddrFile->Address.Type != IP_ADDRESS_V6 || AddrFile->DualStack;
}

static BOOLEAN AddrPortInUseLocked(
    PADDRESS_FILE AddrFile)
{
    PLIST_ENTRY Entry;
    PADDRESS_FILE Current;

    ASSERT(AddrFile != NULL);

    for (Entry = AddressFileListHead.Flink;
         Entry != &AddressFileListHead;
         Entry = Entry->Flink)
    {
        Current = CONTAINING_RECORD(Entry, ADDRESS_FILE, ListEntry);
        if (Current->Port == AddrFile->Port &&
            Current->Protocol == AddrFile->Protocol &&
            AddrHoldsIPv4Port(Current) == AddrHoldsIPv4Port(AddrFile))
            return TRUE;
    }

    return FALSE;
}

static BOOLEAN AddrTcpPortInUseLocked(
    PADDRESS_FILE AddrFile)
{
    PLIST_ENTRY Entry;
    PADDRESS_FILE Current;

    ASSERT(AddrFile != NULL);

    for (Entry = AddressFileListHead.Flink;
         Entry != &AddressFileListHead;
         Entry = Entry->Flink)
    {
        Current = CONTAINING_RECORD(Entry, ADDRESS_FILE, ListEntry);
        if (Current->Protocol == IPPROTO_TCP &&
            Current->Port == AddrFile->Port &&
            (Current->Address.Type == IP_ADDRESS_V6) == (AddrFile->Address.Type == IP_ADDRESS_V6))
            return TRUE;
    }

    return FALSE;
}

NTSTATUS AddrCheckSharing(
    PIP_ADDRESS BindAddress,
    USHORT Port,
    USHORT Protocol,
    BOOLEAN Reuse,
    BOOLEAN Exclusive,
    BOOLEAN DualStack,
    PADDRESS_FILE *SharedFile,
    PBOOLEAN PortHeld)
{
    PLIST_ENTRY CurrentEntry;
    KIRQL OldIrql;
    PADDRESS_FILE Current, Candidate = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    *SharedFile = NULL;
    *PortHeld = FALSE;

    TcpipAcquireSpinLock(&AddressFileListLock, &OldIrql);

    for (CurrentEntry = AddressFileListHead.Flink;
         CurrentEntry != &AddressFileListHead;
         CurrentEntry = CurrentEntry->Flink)
    {
        Current = CONTAINING_RECORD(CurrentEntry, ADDRESS_FILE, ListEntry);

        /* See if this address matches the search criteria */
        if ((Current->Port != Port) || (Current->Protocol != Protocol))
            continue;

        /* A closed UDP address only waits for its last reference, its port stays held */
        if (Protocol == IPPROTO_UDP && !Current->Sharers)
        {
            if (BindAddress->Type != IP_ADDRESS_V6)
                *PortHeld = TRUE;
            continue;
        }

        if (Current->Address.Type != BindAddress->Type)
        {
            if (Current->DualStack && Current->Exclusive)
                Status = STATUS_ACCESS_DENIED;
            else if (DualStack && Exclusive)
                Status = STATUS_ADDRESS_ALREADY_EXISTS;
            else
                continue;
            break;
        }

        if (AddrIsEqual(&Current->Address, BindAddress))
        {
            if (Reuse && Current->Reuse)
            {
                if (AddrAdoptSharer(Current, Protocol))
                    *SharedFile = Current;
            }
            else
            {
                Status = Reuse ? STATUS_ACCESS_DENIED : STATUS_ADDRESS_ALREADY_EXISTS;
            }
            break;
        }

        if (Current->Exclusive && AddrIsUnspecified(&Current->Address))
        {
            Status = STATUS_ACCESS_DENIED;
            break;
        }

        if (Exclusive && AddrIsUnspecified(BindAddress))
        {
            Status = STATUS_ADDRESS_ALREADY_EXISTS;
            break;
        }

        if (BindAddress->Type != IP_ADDRESS_V6)
            *PortHeld = TRUE;
        else if (Reuse && !Candidate)
            Candidate = Current;
    }

    if (NT_SUCCESS(Status) && !*SharedFile && Candidate && AddrAdoptSharer(Candidate, Protocol))
        *SharedFile = Candidate;

    TcpipReleaseSpinLock(&AddressFileListLock, OldIrql);

    return Status;
}

/*
 * FUNCTION: Searches through address file entries to find next match
 * ARGUMENTS:
 *     SearchContext = Pointer to search context
 * RETURNS:
 *     Pointer to referenced address file, NULL if none was found
 */
PADDRESS_FILE AddrSearchNext(
    PAF_SEARCH SearchContext)
{
    PLIST_ENTRY CurrentEntry;
    PIP_ADDRESS IPAddress;
    KIRQL OldIrql;
    PADDRESS_FILE Current = NULL;
    BOOLEAN Found = FALSE;
    PADDRESS_FILE StartingAddrFile;

    TcpipAcquireSpinLock(&AddressFileListLock, &OldIrql);

    if (SearchContext->Next == &AddressFileListHead)
    {
        TcpipReleaseSpinLock(&AddressFileListLock, OldIrql);
        return NULL;
    }

    /* Save this pointer so we can dereference it later */
    StartingAddrFile = CONTAINING_RECORD(SearchContext->Next, ADDRESS_FILE, ListEntry);

    CurrentEntry = SearchContext->Next;

    while (CurrentEntry != &AddressFileListHead) {
        Current = CONTAINING_RECORD(CurrentEntry, ADDRESS_FILE, ListEntry);

        IPAddress = &Current->Address;

        TI_DbgPrint(DEBUG_ADDRFILE, ("Comparing: ((%d, %d, %s), (%d, %d, %s)).\n",
            WN2H(Current->Port),
            Current->Protocol,
            A2S(IPAddress),
            WN2H(SearchContext->Port),
            SearchContext->Protocol,
            A2S(SearchContext->Address)));

        /* See if this address matches the search criteria; a closed address only waits for its last reference */
        if ((Current->Port    == SearchContext->Port) &&
            (Current->Protocol == SearchContext->Protocol) &&
            (ReadNoFence(&Current->Sharers) != 0) &&
            (AddrFileReceiveMatch(Current, SearchContext->Address)) &&
            /* This also takes the reference returned to the caller. An
             * address file being freed is not a match. */
            AddrFileReferenceLive(Current)) {
            /* We've found a match */
            Found = TRUE;
            break;
        }
        CurrentEntry = CurrentEntry->Flink;
    }

    if (Found)
    {
        /* Pin the next surviving address file so the link cannot disappear
         * behind our back. The reference on the returned file was already
         * taken by the match above, before the starting file is released
         * below, which matters when Current == StartingAddrFile. */
        SearchContext->Next = AddrFileNextLive(CurrentEntry->Flink);
    }
    else
        Current = NULL;

    TcpipReleaseSpinLock(&AddressFileListLock, OldIrql);

    DereferenceObject(StartingAddrFile);

    return Current;
}

PADDRESS_FILE AddrFindByWfpEndpointId(
    ULONG64 EndpointId)
{
    PADDRESS_FILE Current, Found = NULL;
    PLIST_ENTRY CurrentEntry;
    KIRQL OldIrql;

    TcpipAcquireSpinLock(&AddressFileListLock, &OldIrql);
    for (CurrentEntry = AddressFileListHead.Flink;
         CurrentEntry != &AddressFileListHead;
         CurrentEntry = CurrentEntry->Flink)
    {
        Current = CONTAINING_RECORD(CurrentEntry, ADDRESS_FILE, ListEntry);
        if (Current->WfpEndpointId == EndpointId)
        {
            if (AddrFileReferenceLive(Current))
                Found = Current;
            break;
        }
    }
    TcpipReleaseSpinLock(&AddressFileListLock, OldIrql);

    return Found;
}

VOID AddrFileFree(
    PVOID Object)
/*
 * FUNCTION: Frees an address file object
 * ARGUMENTS:
 *     Object = Pointer to address file object to free
 */
{
  PADDRESS_FILE AddrFile = Object;
  KIRQL OldIrql;
  PDATAGRAM_RECEIVE_REQUEST ReceiveRequest;
  // PDATAGRAM_SEND_REQUEST SendRequest; See WTF below
  PLIST_ENTRY CurrentEntry;
  BOOLEAN FreeTcpPort;

  TI_DbgPrint(MID_TRACE, ("Called.\n"));

  /* We should not be associated with a connection here */
  ASSERT(!AddrFile->Connection);

  /* Remove address file from the global list */
  TcpipAcquireSpinLock(&AddressFileListLock, &OldIrql);
  RemoveEntryList(&AddrFile->ListEntry);
  if (AddrFile->Protocol == IPPROTO_UDP && !AddrFile->Raw &&
      AddrHoldsIPv4Port(AddrFile) &&
      !AddrPortInUseLocked(AddrFile))
  {
      UDPFreePort(AddrFile->Port);
  }
  FreeTcpPort = AddrFile->Protocol == IPPROTO_TCP && AddrFile->Port && !AddrTcpPortInUseLocked(AddrFile);
  TcpipReleaseSpinLock(&AddressFileListLock, OldIrql);

  WfpShimEndpointClosed(AddrFile->WfpEndpointId);

  IGMPLeaveAllGroups(AddrFile);
  LibIP6LeaveAllGroups(AddrFile);

  /* FIXME: Kill TCP connections on this address file object */

  /* Return pending requests with error */

  TI_DbgPrint(DEBUG_ADDRFILE, ("Aborting receive requests on AddrFile at (0x%X).\n", AddrFile));

  /* Go through pending receive request list and cancel them all */
  while (!IsListEmpty(&AddrFile->ReceiveQueue))
  {
    CurrentEntry = RemoveHeadList(&AddrFile->ReceiveQueue);
    ReceiveRequest = CONTAINING_RECORD(CurrentEntry, DATAGRAM_RECEIVE_REQUEST, ListEntry);
    (*ReceiveRequest->Complete)(ReceiveRequest->Context, STATUS_CANCELLED, 0);
    ExFreePoolWithTag(ReceiveRequest, DATAGRAM_RECV_TAG);
  }

  DGFreeQueuedDatagrams(AddrFile);

  TI_DbgPrint(DEBUG_ADDRFILE, ("Aborting send requests on address file at (0x%X).\n", AddrFile));

#if 0 /* Biggest WTF. All of this was taken care of above as DATAGRAM_RECEIVE_REQUEST. */
  /* Go through pending send request list and cancel them all */
  while (!IsListEmpty(&AddrFile->ReceiveQueue))
  {
    CurrentEntry = RemoveHeadList(&AddrFile->ReceiveQueue);
    SendRequest = CONTAINING_RECORD(CurrentEntry, DATAGRAM_SEND_REQUEST, ListEntry);
    (*SendRequest->Complete)(SendRequest->Context, STATUS_CANCELLED, 0);
    ExFreePoolWithTag(SendRequest, DATAGRAM_SEND_TAG);
  }
#endif

  /* Protocol specific handling */
  switch (AddrFile->Protocol) {
  case IPPROTO_TCP:
    if (FreeTcpPort)
    {
        TCPFreePortForAddress(&AddrFile->Address, AddrFile->Port);
    }
    break;

  case IPPROTO_UDP:
    if (AddrFile->Address.Type == IP_ADDRESS_V6)
        LibUDPClose(AddrFile);
    break;
  }

  RemoveEntityByContext(AddrFile);

  ExDeleteResourceLite(&AddrFile->Resource);

  ExFreePoolWithTag(Object, ADDR_FILE_TAG);
}


VOID ControlChannelFree(
    PVOID Object)
/*
 * FUNCTION: Frees an address file object
 * ARGUMENTS:
 *     Object = Pointer to address file object to free
 */
{
    ExFreePoolWithTag(Object, CONTROL_CHANNEL_TAG);
}


static BOOLEAN AddrClassifyBind(
  PIP_ADDRESS Address,
  PUSHORT Port,
  BOOLEAN WildcardPort,
  BOOLEAN DualStack,
  USHORT Protocol,
  BOOLEAN Raw,
  ULONG64 EndpointId,
  BOOLEAN Redirect)
{
  WFP_SHIM_ENDPOINT Endpoint;

  RtlZeroMemory(&Endpoint, sizeof(Endpoint));
  Endpoint.EndpointId = EndpointId;
  Endpoint.WildcardAddress = AddrIsUnspecified(Address);
  Endpoint.WildcardPort = WildcardPort;
  Endpoint.Raw = Raw || (Protocol != IPPROTO_TCP && Protocol != IPPROTO_UDP);
  Endpoint.Protocol = (UCHAR)Protocol;
  if (Address->Type == IP_ADDRESS_V4)
    Endpoint.LocalAddress = DN2H(Address->Address.IPv4Address);
  Endpoint.LocalPort = WN2H(*Port);
  Endpoint.InterfaceType = (Endpoint.LocalAddress >> 24) == 127 ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
  Endpoint.ProcessId = PsGetCurrentProcessId();

  if (Address->Type == IP_ADDRESS_V6 && !(DualStack && Endpoint.WildcardAddress))
  {
    if (!Redirect)
      return TRUE;

    if (!WfpShimRedirectBindV6(&Endpoint, Address->Address.IPv6Address, &Address->ScopeId))
      return FALSE;

    *Port = WH2N(Endpoint.LocalPort);
    return TRUE;
  }

  if (!Redirect)
    return WfpShimAuthorizeBind(&Endpoint);

  if (!WfpShimRedirectBind(&Endpoint))
    return FALSE;

  if (Address->Type == IP_ADDRESS_V4)
  {
    AddrInitIPv4(Address, DH2N(Endpoint.LocalAddress));
  }
  else if (Endpoint.LocalAddress != 0)
    return FALSE;

  *Port = WH2N(Endpoint.LocalPort);
  return TRUE;
}

/*
 * FUNCTION: Open an address file object
 * ARGUMENTS:
 *     Request  = Pointer to TDI request structure for this request
 *     Address  = Pointer to address to be opened
 *     Protocol = Protocol on which to open the address
 *     Shared   = Specifies if the address is opened for shared access
 *     Options  = Pointer to option buffer
 * RETURNS:
 *     Status of operation
 */
NTSTATUS FileOpenAddress(
  PTDI_REQUEST Request,
  PTA_IP_ADDRESS Address,
  USHORT Protocol,
  BOOLEAN Raw,
  BOOLEAN Shared,
  BOOLEAN Exclusive,
  PVOID Options)
{
  PADDRESS_FILE AddrFile, SharedFile = NULL;
  PIP_INTERFACE Interface;
  UINT AllocatedPort;
  IP_ADDRESS BindAddress;
  USHORT BindPort;
  NTSTATUS Status;
  BOOLEAN DualStack, PortHeld = FALSE;
  ULONG64 EndpointId;

  TI_DbgPrint(MID_TRACE, ("Called (Proto %d).\n", Protocol));

  Status = AddrGetAddress((PTRANSPORT_ADDRESS)Address, &BindAddress, &BindPort);
  if (!NT_SUCCESS(Status))
    return Status;

  DualStack = (Address->TAAddressCount == 2);
  if (DualStack && TCPUnmapFromDualStack(&BindAddress))
      DualStack = FALSE;

  EndpointId = InterlockedIncrement64(&NextWfpEndpointId);
  if (!AddrClassifyBind(&BindAddress, &BindPort, BindPort == 0, DualStack, Protocol, Raw, EndpointId, TRUE))
    return STATUS_ACCESS_DENIED;

  /* If it's shared and has a port specified, look for a match */
  if (BindPort != 0)
  {
    Status = AddrCheckSharing(&BindAddress, BindPort, Protocol, Shared, Exclusive, DualStack, &SharedFile, &PortHeld);
    if (!NT_SUCCESS(Status))
        return Status;
    if (SharedFile != NULL && Protocol != IPPROTO_UDP)
    {
        if (!AddrClassifyBind(&BindAddress, &BindPort, FALSE, DualStack, Protocol, SharedFile->Raw, SharedFile->WfpEndpointId, FALSE))
        {
            DereferenceObject(SharedFile);
            return STATUS_ACCESS_DENIED;
        }
        Request->Handle.AddressHandle = SharedFile;
        return STATUS_SUCCESS;
    }
  }

  AddrFile = ExAllocatePoolWithTag(NonPagedPool, sizeof(ADDRESS_FILE),
                                   ADDR_FILE_TAG);
  if (!AddrFile) {
    TI_DbgPrint(MIN_TRACE, ("Insufficient resources.\n"));
    if (SharedFile != NULL)
        DereferenceObject(SharedFile);
    return STATUS_INSUFFICIENT_RESOURCES;
  }

  RtlZeroMemory(AddrFile, sizeof(ADDRESS_FILE));
  ExInitializeRundownProtection(&AddrFile->ReceiveDatagramRundown);

  AddrFile->RefCount = 1;
  AddrFile->Free = AddrFileFree;
  AddrFile->Sharers = 1;
  AddrFile->ReceiveWindow = DG_QUEUE_LIMIT;
  AddrFile->Reuse = Shared;
  AddrFile->Exclusive = Exclusive;
  AddrFile->DualStack = DualStack;
  AddrFile->Raw = Raw;

  /* Set our default options */
  AddrFile->TTL = 128;
  AddrFile->MulticastTTL = 1;
  AddrFile->MulticastLoop = TRUE;
  AddrFile->DF = 0;
  AddrFile->BCast = 1;
  AddrFile->HeaderIncl = 0;
  AddrFile->ProcessId = PsGetCurrentProcessId();
  AddrFile->WfpEndpointId = EndpointId;

  _SEH2_TRY {
      PTEB Teb;

      Teb = PsGetCurrentThreadTeb();
      if (Teb != NULL)
         AddrFile->SubProcessTag = Teb->SubProcessTag;
  } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
      AddrFile->SubProcessTag = 0;
  } _SEH2_END;

  KeQuerySystemTime(&AddrFile->CreationTime);

  /* Make sure address is a local unicast address or 0 */
  AddrFile->Family = Address->Address[0].AddressType;
  AddrFile->Address = BindAddress;

  if (AddrFile->Address.Type == IP_ADDRESS_V6) {
      if (!AddrIsUnspecified(&AddrFile->Address) &&
          !LibIPIsLocalAddress(&AddrFile->Address)) {
          if (SharedFile != NULL)
              DereferenceObject(SharedFile);
          ExFreePoolWithTag(AddrFile, ADDR_FILE_TAG);
          return STATUS_INVALID_ADDRESS;
      }
  } else if (!AddrIsUnspecified(&AddrFile->Address)) {
      Interface = AddrLocateInterface(&AddrFile->Address);
      if (!Interface) {
	  TI_DbgPrint(MIN_TRACE, ("Non-local address given (0x%X).\n", A2S(&AddrFile->Address)));
	  if (SharedFile != NULL)
	      DereferenceObject(SharedFile);
	  ExFreePoolWithTag(AddrFile, ADDR_FILE_TAG);
	  return STATUS_INVALID_ADDRESS;
      }
      IPDereferenceInterface(Interface);
  }

  TI_DbgPrint(MID_TRACE, ("Opening address %s for communication (P=%d U=%d).\n",
    A2S(&AddrFile->Address), Protocol, IPPROTO_UDP));

  /* Protocol specific handling */
  switch (Raw && (Protocol == IPPROTO_TCP || Protocol == IPPROTO_UDP) ? IPPROTO_RAW : Protocol) {
  case IPPROTO_TCP:
      if (BindPort)
      {
          /* The client specified an explicit port so we force a bind to this */
          AllocatedPort = TCPAllocatePortForAddress(&AddrFile->Address, BindPort);
          if (AllocatedPort == (UINT)-1 && PortHeld)
              AllocatedPort = BindPort;

          /* Check for bind success */
          if (AllocatedPort == (UINT)-1)
          {
              ExFreePoolWithTag(AddrFile, ADDR_FILE_TAG);
              return STATUS_ADDRESS_ALREADY_EXISTS;
          }
          AddrFile->Port = AllocatedPort;

          /* Sanity check */
          ASSERT(BindPort == AddrFile->Port);
      }
      else
      {
          /* The client is trying to bind to a local address so allocate a port now too */
          AllocatedPort = TCPAllocatePortForAddress(&AddrFile->Address, 0);

          /* Check for bind success */
          if (AllocatedPort == (UINT)-1)
          {
              ExFreePoolWithTag(AddrFile, ADDR_FILE_TAG);
              return STATUS_ADDRESS_ALREADY_EXISTS;
          }
          AddrFile->Port = AllocatedPort;
      }

      if (AddrFile->Address.Type != IP_ADDRESS_V6)
          AddEntity(CO_TL_ENTITY, AddrFile, CO_TL_TCP);

      AddrFile->Send = NULL; /* TCPSendData */
      break;

  case IPPROTO_UDP:
      if (AddrFile->Address.Type == IP_ADDRESS_V6)
      {
          USHORT UdpPort;
          BOOLEAN ReserveIPv4 = DualStack && (SharedFile == NULL || !SharedFile->DualStack);
          UINT Attempts = UDP_DYNAMIC_PORTS;

          do
          {
              AllocatedPort = BindPort;
              if (ReserveIPv4)
              {
                  AllocatedPort = UDPAllocatePort(BindPort);
                  if (AllocatedPort == (UINT)-1)
                  {
                      Status = STATUS_ADDRESS_ALREADY_EXISTS;
                      break;
                  }
              }

              Status = LibUDPOpen(AddrFile, (USHORT)AllocatedPort, &UdpPort);
              if (ReserveIPv4 && !NT_SUCCESS(Status))
                  UDPFreePort(AllocatedPort);
          } while (Status == STATUS_ADDRESS_ALREADY_EXISTS && ReserveIPv4 && BindPort == 0 && --Attempts != 0);

          if (!NT_SUCCESS(Status))
          {
              if (SharedFile != NULL)
                  DereferenceObject(SharedFile);
              ExFreePoolWithTag(AddrFile, ADDR_FILE_TAG);
              return Status;
          }
          AddrFile->Port = UdpPort;
          AddrFile->Send = LibUDPSendDatagram;
          break;
      }

      TI_DbgPrint(MID_TRACE,("Allocating udp port\n"));
      if (SharedFile != NULL)
          AllocatedPort = BindPort;
      else
          AllocatedPort = UDPAllocatePort(BindPort);
      if (AllocatedPort == (UINT)-1 && PortHeld)
          AllocatedPort = BindPort;

      if ((BindPort &&
           AllocatedPort != BindPort) ||
           AllocatedPort == (UINT)-1)
      {
          if (SharedFile != NULL)
              DereferenceObject(SharedFile);
          ExFreePoolWithTag(AddrFile, ADDR_FILE_TAG);
          return STATUS_ADDRESS_ALREADY_EXISTS;
      }
      AddrFile->Port = AllocatedPort;

      TI_DbgPrint(MID_TRACE,("Setting port %d (wanted %d)\n",
                             AddrFile->Port,
                             BindPort));

      AddEntity(CL_TL_ENTITY, AddrFile, CL_TL_UDP);

      AddrFile->Send = UDPSendDatagram;
      break;

  case IPPROTO_ICMP:
    if (AddrFile->Address.Type == IP_ADDRESS_V6)
    {
        ExFreePoolWithTag(AddrFile, ADDR_FILE_TAG);
        return STATUS_INVALID_PARAMETER;
    }
    AddrFile->Port = 0;
    AddrFile->Send = ICMPSendDatagram;

    /* FIXME: Verify this */
    AddEntity(ER_ENTITY, AddrFile, ER_ICMP);
    break;

  default:
    if (AddrFile->Address.Type == IP_ADDRESS_V6)
    {
        ExFreePoolWithTag(AddrFile, ADDR_FILE_TAG);
        return STATUS_INVALID_PARAMETER;
    }
    /* Use raw IP for all other protocols */
    AddrFile->Port = 0;
    AddrFile->Send = RawIPSendDatagram;

    /* FIXME: Verify this */
    AddEntity(CL_TL_ENTITY, AddrFile, 0);
    break;
  }

  TI_DbgPrint(MID_TRACE, ("IP protocol number for address file object is %d.\n",
    Protocol));

  TI_DbgPrint(MID_TRACE, ("Port number for address file object is %d.\n",
    WN2H(AddrFile->Port)));

  /* Set protocol */
  AddrFile->Protocol = Protocol;

  /* Initialize receive and transmit queues */
  InitializeListHead(&AddrFile->ReceiveQueue);
  InitializeListHead(&AddrFile->DatagramQueue);
  InitializeListHead(&AddrFile->TransmitQueue);

  /* Initialize spin lock that protects the address file object */
  ExInitializeResourceLite(&AddrFile->Resource);

  /* Return address file object */
  Request->Handle.AddressHandle = AddrFile;

  /* Add address file to global list */
  ExInterlockedInsertTailList(
    &AddressFileListHead,
    &AddrFile->ListEntry,
    &AddressFileListLock);

  if (SharedFile != NULL)
      DereferenceObject(SharedFile);

  if (!AddrClassifyBind(&AddrFile->Address, &AddrFile->Port, BindPort == 0, DualStack, Protocol, Raw, AddrFile->WfpEndpointId, FALSE))
  {
      Request->Handle.AddressHandle = NULL;
      DereferenceObject(AddrFile);
      return STATUS_ACCESS_DENIED;
  }

  TI_DbgPrint(MAX_TRACE, ("Leaving.\n"));

  return STATUS_SUCCESS;
}


/*
 * FUNCTION: Closes an address file object
 * ARGUMENTS:
 *     Request = Pointer to TDI request structure for this request
 * RETURNS:
 *     Status of operation
 */
NTSTATUS FileCloseAddress(
  PTDI_REQUEST Request)
{
  PADDRESS_FILE AddrFile = Request->Handle.AddressHandle;
  PCONNECTION_ENDPOINT Listener;

  if (!Request->Handle.AddressHandle) return STATUS_INVALID_PARAMETER;

  LockObject(AddrFile);

  if (InterlockedDecrement(&AddrFile->Sharers) != 0)
  {
      /* Still other guys have open handles to this, so keep it around */
      UnlockObject(AddrFile);
      return STATUS_SUCCESS;
  }

  /* We have to close this listener because we started it */
  Listener = AddrFile->Listener;
  UnlockObject(AddrFile);
  if( Listener )
  {
      TCPClose( Listener );

      LockObject(AddrFile);
      if (AddrFile->Port)
      {
          TCPFreePortForAddress(&AddrFile->Address, AddrFile->Port);
          AddrFile->Port = 0;
      }
      UnlockObject(AddrFile);
  }

  DereferenceObject(AddrFile);

  TI_DbgPrint(MAX_TRACE, ("Leaving.\n"));

  return STATUS_SUCCESS;
}


/*
 * FUNCTION: Opens a connection file object
 * ARGUMENTS:
 *     Request       = Pointer to TDI request structure for this request
 *     ClientContext = Pointer to client context information
 * RETURNS:
 *     Status of operation
 */
NTSTATUS FileOpenConnection(
  PTDI_REQUEST Request,
  PVOID ClientContext)
{
  NTSTATUS Status;
  PCONNECTION_ENDPOINT Connection;

  TI_DbgPrint(MID_TRACE, ("Called.\n"));

  Connection = TCPAllocateConnectionEndpoint( ClientContext );

  if( !Connection ) return STATUS_NO_MEMORY;

  Status = TCPSocket( Connection, AF_INET, SOCK_STREAM, IPPROTO_TCP );

  if( !NT_SUCCESS(Status) ) {
      DereferenceObject( Connection );
      return Status;
  }

  /* Return connection endpoint file object */
  Request->Handle.ConnectionContext = Connection;

  TI_DbgPrint(MAX_TRACE, ("Leaving.\n"));

  return STATUS_SUCCESS;
}

/*
 * FUNCTION: Closes an connection file object
 * ARGUMENTS:
 *     Request = Pointer to TDI request structure for this request
 * RETURNS:
 *     Status of operation
 */
NTSTATUS FileCloseConnection(
  PTDI_REQUEST Request)
{
  PCONNECTION_ENDPOINT Connection;

  TI_DbgPrint(MID_TRACE, ("Called.\n"));

  Connection = Request->Handle.ConnectionContext;

  if (!Connection) return STATUS_INVALID_PARAMETER;

  TCPClose( Connection );

  Request->Handle.ConnectionContext = NULL;

  TI_DbgPrint(MAX_TRACE, ("Leaving.\n"));

  return STATUS_SUCCESS;
}

/*
 * FUNCTION: Opens a control channel file object
 * ARGUMENTS:
 *     Request = Pointer to TDI request structure for this request
 * RETURNS:
 *     Status of operation
 */
NTSTATUS FileOpenControlChannel(
    PTDI_REQUEST Request)
{
  PCONTROL_CHANNEL ControlChannel;
  TI_DbgPrint(MID_TRACE, ("Called.\n"));

  ControlChannel = ExAllocatePoolWithTag(NonPagedPool, sizeof(*ControlChannel),
                                         CONTROL_CHANNEL_TAG);

  if (!ControlChannel) {
    TI_DbgPrint(MIN_TRACE, ("Insufficient resources.\n"));
    return STATUS_INSUFFICIENT_RESOURCES;
  }

  RtlZeroMemory(ControlChannel, sizeof(CONTROL_CHANNEL));

  /* Make sure address is a local unicast address or 0 */

  /* Locate address entry. If specified address is 0, a random address is chosen */

  /* Initialize receive and transmit queues */
  InitializeListHead(&ControlChannel->ListEntry);

  /* Initialize spin lock that protects the address file object */
  KeInitializeSpinLock(&ControlChannel->Lock);

  ControlChannel->RefCount = 1;
  ControlChannel->Free = ControlChannelFree;

  /* Return address file object */
  Request->Handle.ControlChannel = ControlChannel;

  TI_DbgPrint(MAX_TRACE, ("Leaving.\n"));

  return STATUS_SUCCESS;
}

/*
 * FUNCTION: Closes a control channel file object
 * ARGUMENTS:
 *     Request = Pointer to TDI request structure for this request
 * RETURNS:
 *     Status of operation
 */
NTSTATUS FileCloseControlChannel(
  PTDI_REQUEST Request)
{
  if (!Request->Handle.ControlChannel) return STATUS_INVALID_PARAMETER;

  DereferenceObject((PCONTROL_CHANNEL)Request->Handle.ControlChannel);

  Request->Handle.ControlChannel = NULL;

  return STATUS_SUCCESS;
}

/* EOF */
