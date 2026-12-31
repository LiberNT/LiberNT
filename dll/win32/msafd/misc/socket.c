/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Life of a socket: creation, taking over from another process, duplicating and closing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

#define MULTIPOINT_FLAGS (WSA_FLAG_MULTIPOINT_C_ROOT | WSA_FLAG_MULTIPOINT_C_LEAF | \
                          WSA_FLAG_MULTIPOINT_D_ROOT | WSA_FLAG_MULTIPOINT_D_LEAF)
#define FIRST_LINGER_SLEEP 110
#define LONGEST_LINGER_SLEEP 1000
#define CLOSE_ATTEMPTS 10

PSOCKET_INFORMATION SocketListHead;
CRITICAL_SECTION SocketListLock;

/* The caller holds the list lock */
static PSOCKET_INFORMATION
FindSocket(
    _In_ SOCKET Handle)
{
    PSOCKET_INFORMATION Socket = SocketListHead;

    while (Socket && Socket->Handle != Handle)
        Socket = Socket->NextSocket;
    return Socket;
}

/* The caller holds the list lock */
static BOOLEAN
RemoveSocket(
    _In_ PSOCKET_INFORMATION Socket)
{
    PSOCKET_INFORMATION *Link = &SocketListHead;

    while (*Link && *Link != Socket)
        Link = &(*Link)->NextSocket;
    if (!*Link)
        return FALSE;
    *Link = Socket->NextSocket;
    return TRUE;
}

static PSOCKET_INFORMATION
AllocateSocket(VOID)
{
    PSOCKET_INFORMATION Socket = HeapAlloc(GlobalHeap, HEAP_ZERO_MEMORY, sizeof(*Socket));

    if (!Socket)
        return NULL;
    Socket->SharedData = HeapAlloc(GlobalHeap, HEAP_ZERO_MEMORY, sizeof(*Socket->SharedData));
    if (!Socket->SharedData)
    {
        HeapFree(GlobalHeap, 0, Socket);
        return NULL;
    }
    InitializeCriticalSection(&Socket->Lock);
    Socket->Handle = INVALID_SOCKET;
    Socket->RefCount = 1;
    Socket->SharedData->RefCount = 1;
    Socket->SharedDataHandle = INVALID_HANDLE_VALUE;
    Socket->LocalAddress = (PSOCKADDR)&Socket->SharedData->WSLocalAddress;
    Socket->RemoteAddress = (PSOCKADDR)&Socket->SharedData->WSRemoteAddress;
    return Socket;
}

VOID
SockDereferenceSocket(PSOCKET_INFORMATION Socket)
{
    if (InterlockedDecrement(&Socket->RefCount))
        return;
    DeleteCriticalSection(&Socket->Lock);
    HeapFree(GlobalHeap, 0, Socket->SharedData);
    HeapFree(GlobalHeap, 0, Socket);
}

/* The helper frees its context with this notification, so it is told once and its answer changes nothing */
static VOID
ReleaseHelper(
    _Inout_ PSOCKET_INFORMATION Socket)
{
    HANDLE Address, Connection;

    MsafdNotifyHelper(Socket, WSH_NOTIFY_CLOSE);
    Socket->HelperContext = NULL;

    Address = InterlockedExchangePointer(&Socket->TdiAddressHandle, NULL);
    Connection = InterlockedExchangePointer(&Socket->TdiConnectionHandle, NULL);
    if (Address)
        NtClose(Address);
    if (Connection)
        NtClose(Connection);
}

static INT
ChooseProtocol(
    _In_ const WSAPROTOCOL_INFOW *Info,
    _Inout_ PINT Family,
    _Inout_ PINT Type,
    _Inout_ PINT Protocol)
{
    if (*Family == AF_UNSPEC || *Family == FROM_PROTOCOL_INFO)
        *Family = Info->iAddressFamily;
    if (*Type == 0 || *Type == FROM_PROTOCOL_INFO)
        *Type = Info->iSocketType;
    if (*Protocol == 0 || *Protocol == FROM_PROTOCOL_INFO)
        *Protocol = Info->iProtocol;
    if (*Family <= AF_UNSPEC)
        return WSAEAFNOSUPPORT;

    if (*Type == 0)
    {
        if (*Family != AF_UNIX && *Protocol == IPPROTO_UDP)
            *Type = SOCK_DGRAM;
        else if (*Family != AF_UNIX && *Protocol == IPPROTO_RAW)
            *Type = SOCK_RAW;
        else
            *Type = SOCK_STREAM;
    }
    if (*Protocol == 0 && *Family != AF_UNIX)
    {
        if (*Type == SOCK_DGRAM)
            *Protocol = IPPROTO_UDP;
        else if (*Type == SOCK_RAW)
            *Protocol = IPPROTO_RAW;
        else
            *Protocol = IPPROTO_TCP;
    }
    return NO_ERROR;
}

static INT
ChooseEndpointFlags(
    _In_ DWORD ServiceFlags,
    _In_ INT Type,
    _In_ DWORD Flags,
    _Out_ PDWORD EndpointFlags)
{
    *EndpointFlags = Type == SOCK_RAW ? AFD_ENDPOINT_RAW : 0;
    if (ServiceFlags & XP1_CONNECTIONLESS)
    {
        if (Type != SOCK_DGRAM && Type != SOCK_RAW)
            return WSAEINVAL;
        *EndpointFlags |= AFD_ENDPOINT_CONNECTIONLESS;
    }
    if (ServiceFlags & XP1_MESSAGE_ORIENTED)
    {
        if (Type == SOCK_STREAM && !(ServiceFlags & XP1_PSEUDO_STREAM))
            return WSAEINVAL;
        *EndpointFlags |= AFD_ENDPOINT_MESSAGE_ORIENTED;
    }
    if (!(Flags & MULTIPOINT_FLAGS))
        return NO_ERROR;

    if (!(ServiceFlags & XP1_SUPPORT_MULTIPOINT))
        return WSAEINVAL;
    *EndpointFlags |= AFD_ENDPOINT_MULTIPOINT;
    if (Flags & WSA_FLAG_MULTIPOINT_C_ROOT)
    {
        if (!(ServiceFlags & XP1_MULTIPOINT_CONTROL_PLANE) || (Flags & WSA_FLAG_MULTIPOINT_C_LEAF))
            return WSAEINVAL;
        *EndpointFlags |= AFD_ENDPOINT_C_ROOT;
    }
    if (Flags & WSA_FLAG_MULTIPOINT_D_ROOT)
    {
        if (!(ServiceFlags & XP1_MULTIPOINT_DATA_PLANE) || (Flags & WSA_FLAG_MULTIPOINT_D_LEAF))
            return WSAEINVAL;
        *EndpointFlags |= AFD_ENDPOINT_D_ROOT;
    }
    return NO_ERROR;
}

/* The transport and the kind of endpoint go to the driver as an extended attribute of the open request */
static INT
OpenEndpoint(
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ PCUNICODE_STRING Transport,
    _In_ GROUP Group,
    _In_ DWORD EndpointFlags)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Afd\\Endpoint");
    OBJECT_ATTRIBUTES Attributes;
    PFILE_FULL_EA_INFORMATION Attribute;
    PAFD_CREATE_PACKET Packet;
    ULONG PacketSize, Size;
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle;
    NTSTATUS Status;

    PacketSize = FIELD_OFFSET(AFD_CREATE_PACKET, TransportName) + Transport->Length + sizeof(WCHAR);
    if (PacketSize > MAXUSHORT)
        return WSAENOBUFS;
    Size = FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + AFD_PACKET_COMMAND_LENGTH + 1 + PacketSize;
    Attribute = HeapAlloc(GlobalHeap, HEAP_ZERO_MEMORY, Size);
    if (!Attribute)
        return WSAENOBUFS;

    Attribute->EaNameLength = AFD_PACKET_COMMAND_LENGTH;
    Attribute->EaValueLength = (USHORT)PacketSize;
    RtlCopyMemory(Attribute->EaName, AfdCommand, AFD_PACKET_COMMAND_LENGTH);
    Packet = (PAFD_CREATE_PACKET)(Attribute->EaName + AFD_PACKET_COMMAND_LENGTH + 1);
    Packet->EndpointFlags = EndpointFlags;
    Packet->GroupID = Group;
    Packet->AddressFamily = Shared->AddressFamily;
    Packet->SocketType = Shared->SocketType;
    Packet->Protocol = Shared->Protocol;
    Packet->SizeOfTransportName = Transport->Length;
    RtlCopyMemory(Packet->TransportName, Transport->Buffer, Transport->Length);

    InitializeObjectAttributes(&Attributes, &Name,
                               OBJ_CASE_INSENSITIVE | (Shared->CreateFlags & WSA_FLAG_NO_HANDLE_INHERIT ? 0 : OBJ_INHERIT), NULL,
                               NULL);
    Status = NtCreateFile(&Handle, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &Attributes, &Iosb, NULL, 0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN_IF, 0, Attribute, Size);
    HeapFree(GlobalHeap, 0, Attribute);
    if (!NT_SUCCESS(Status))
        return TranslateNtStatusError(Status);
    Socket->Handle = (SOCKET)Handle;
    return NO_ERROR;
}

/* A socket that nobody has seen yet */
static VOID
DiscardSocket(
    _In_ PSOCKET_INFORMATION Socket)
{
    ReleaseHelper(Socket);
    if (Socket->Handle != INVALID_SOCKET)
        NtClose((HANDLE)Socket->Handle);
    SockDereferenceSocket(Socket);
}

INT
MsafdCreateSocket(
    _Inout_ PMSAFD_CALL Call,
    _In_ INT Family,
    _In_ INT Type,
    _In_ INT Protocol,
    _In_ const WSAPROTOCOL_INFOW *Info,
    _In_ GROUP Group,
    _In_ DWORD Flags,
    _Out_ PSOCKET_INFORMATION *Created)
{
    PSOCKET_INFORMATION Socket;
    PSOCK_SHARED_INFO Shared;
    UNICODE_STRING Transport = { 0 };
    LARGE_INTEGER Value;
    DWORD EndpointFlags;
    INT Error;

    Error = ChooseProtocol(Info, &Family, &Type, &Protocol);
    if (Error != NO_ERROR)
        return Error;
    Socket = AllocateSocket();
    if (!Socket)
        return WSAENOBUFS;

    Shared = Socket->SharedData;
    Error = SockGetTdiName(&Family, &Type, &Protocol, Group, Flags, &Transport, &Socket->HelperContext, &Socket->HelperData,
                           &Socket->HelperEvents);
    if (Error != NO_ERROR)
    {
        Socket->HelperContext = NULL;
    }
    else
    {
        Shared->State = SocketOpen;
        Shared->AddressFamily = Family;
        Shared->SocketType = Type;
        Shared->Protocol = Protocol;
        Shared->SizeOfLocalAddress = Socket->HelperData->MaxWSAddressLength;
        Shared->SizeOfRemoteAddress = Socket->HelperData->MaxWSAddressLength;
        Shared->UseDelayedAcceptance = Socket->HelperData->UseDelayedAcceptance;
        Shared->CreateFlags = Flags;
        Shared->ServiceFlags1 = Info->dwServiceFlags1;
        if (Type == SOCK_DGRAM || Type == SOCK_RAW)
            Shared->ServiceFlags1 |= XP1_CONNECTIONLESS;
        Shared->ProviderFlags = Info->dwProviderFlags;
        Shared->CatalogEntryId = Info->dwCatalogEntryId;
        Socket->ProtocolInfo = *Info;
        Socket->ProtocolInfo.dwServiceFlags3 = 0;
        Socket->ProtocolInfo.dwServiceFlags4 = 0;

        Error = ChooseEndpointFlags(Shared->ServiceFlags1, Type, Flags, &EndpointFlags);
        if (Error == NO_ERROR)
            Error = OpenEndpoint(Socket, &Transport, Group, EndpointFlags);
    }
    HeapFree(GetProcessHeap(), 0, Transport.Buffer);

    if (Error == NO_ERROR)
    {
        if (Group && MsafdGetInformation(Call, Socket, AFD_INFO_GROUP_ID_TYPE, &Value) == NO_ERROR)
        {
            Shared->GroupID = Value.u.LowPart;
            Shared->GroupType = Value.u.HighPart;
        }
        if (MsafdGetInformation(Call, Socket, AFD_INFO_SEND_WINDOW_SIZE, &Value) == NO_ERROR)
            Shared->SizeOfSendBuffer = Value.u.LowPart;
        if (MsafdGetInformation(Call, Socket, AFD_INFO_RECEIVE_WINDOW_SIZE, &Value) == NO_ERROR)
            Shared->SizeOfRecvBuffer = Value.u.LowPart;
        Error = MsafdStoreContext(Call, Socket);
    }
    if (Error != NO_ERROR)
    {
        DiscardSocket(Socket);
        return Error;
    }

    *Created = Socket;
    EnterCriticalSection(&SocketListLock);
    Socket->NextSocket = InterlockedExchangePointer((PVOID *)&SocketListHead, Socket);
    LeaveCriticalSection(&SocketListLock);
    return NO_ERROR;
}

/* The socket library keeps an entry of its own for each handle */
INT
MsafdAnnounceSocket(
    _In_ PSOCKET_INFORMATION Socket)
{
    INT Error = NO_ERROR;

    if (Upcalls.lpWPUModifyIFSHandle(Socket->ProtocolInfo.dwCatalogEntryId, Socket->Handle, &Error) != INVALID_SOCKET)
        return NO_ERROR;
    return Error == NO_ERROR ? WSAENOBUFS : Error;
}

static NTSTATUS
ReadContext(
    _Inout_ PMSAFD_CALL Call,
    _In_ SOCKET Handle,
    _Out_ PSOCK_SHARED_INFO Shared)
{
    PSOCKET_CONTEXT Context;
    ULONG Size = 0;
    NTSTATUS Status;

    Status = MsafdCallDriver(Call, Handle, IOCTL_AFD_GET_CONTEXT_SIZE, NULL, 0, &Size, sizeof(Size), NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Size < sizeof(*Context))
        return STATUS_INVALID_HANDLE;

    Context = HeapAlloc(GlobalHeap, HEAP_ZERO_MEMORY, Size);
    if (!Context)
        return STATUS_NO_MEMORY;
    Status = MsafdCallDriver(Call, Handle, IOCTL_AFD_GET_CONTEXT, NULL, 0, Context, Size, NULL);
    *Shared = Context->SharedData;
    HeapFree(GlobalHeap, 0, Context);
    if (NT_SUCCESS(Status)
        && (Shared->AddressFamily == 0 || Shared->SocketType == 0 || Shared->CatalogEntryId == 0 || Shared->SizeOfLocalAddress <= 0
            || Shared->SizeOfLocalAddress > (INT)sizeof(Shared->WSLocalAddress)))
        return STATUS_INVALID_HANDLE;
    return Status;
}

/* An endpoint that another process created or that was inherited: the driver keeps what is needed to go on with it */
static INT
AdoptSocket(
    _Inout_ PMSAFD_CALL Call,
    _In_ SOCKET Handle,
    _In_opt_ const WSAPROTOCOL_INFOW *Info,
    _Out_ PSOCKET_INFORMATION *Adopted)
{
    PSOCKET_INFORMATION Socket, Existing;
    PSOCK_SHARED_INFO Shared;
    UNICODE_STRING Transport = { 0 };
    NTSTATUS Status;
    ULONG Size;
    INT Error;

    Socket = AllocateSocket();
    if (!Socket)
        return WSAENOBUFS;
    Shared = Socket->SharedData;
    Status = ReadContext(Call, Handle, Shared);
    Error = NT_SUCCESS(Status) ? NO_ERROR : Status == STATUS_NO_MEMORY ? WSAENOBUFS : WSAENOTSOCK;
    if (Error == NO_ERROR)
    {
        Error = SockGetTdiName(&Shared->AddressFamily, &Shared->SocketType, &Shared->Protocol, 0, Shared->CreateFlags, &Transport,
                               &Socket->HelperContext, &Socket->HelperData, &Socket->HelperEvents);
        if (Error != NO_ERROR)
            Socket->HelperContext = NULL;
        HeapFree(GetProcessHeap(), 0, Transport.Buffer);
    }
    if (Error != NO_ERROR)
    {
        DiscardSocket(Socket);
        return Error;
    }

    Shared->RefCount = 1;
    if (Info)
    {
        Socket->ProtocolInfo = *Info;
        Socket->ProtocolInfo.dwServiceFlags3 = 0;
        Socket->ProtocolInfo.dwServiceFlags4 = 0;
    }
    else
    {
        Socket->ProtocolInfo.dwServiceFlags1 = Shared->ServiceFlags1;
        Socket->ProtocolInfo.dwProviderFlags = Shared->ProviderFlags;
        Socket->ProtocolInfo.dwCatalogEntryId = Shared->CatalogEntryId;
        Socket->ProtocolInfo.iVersion = 2;
        Socket->ProtocolInfo.iAddressFamily = Shared->AddressFamily;
        Socket->ProtocolInfo.iSocketType = Shared->SocketType;
        Socket->ProtocolInfo.iProtocol = Shared->Protocol;
        Socket->ProtocolInfo.iMaxSockAddr = Socket->HelperData->MaxWSAddressLength;
        Socket->ProtocolInfo.iMinSockAddr = Socket->HelperData->MinWSAddressLength;
    }

    /* Another thread may have been first, or may have closed the handle by now */
    EnterCriticalSection(&SocketListLock);
    Existing = FindSocket(Handle);
    if (!Existing)
    {
        Status = MsafdCallDriver(Call, Handle, IOCTL_AFD_GET_CONTEXT_SIZE, NULL, 0, &Size, sizeof(Size), NULL);
        if (NT_SUCCESS(Status))
        {
            Socket->Handle = Handle;
            Socket->NextSocket = SocketListHead;
            SocketListHead = Socket;
        }
        else
        {
            Error = WSAENOTSOCK;
        }
    }
    LeaveCriticalSection(&SocketListLock);

    if (Existing || Error != NO_ERROR)
    {
        DiscardSocket(Socket);
        Socket = Existing;
    }
    else if (Shared->State != SocketOpen)
    {
        MsafdRefreshTdiHandles(Call, Socket);
    }
    *Adopted = Socket;
    return Error;
}

PSOCKET_INFORMATION
GetSocketStructure(SOCKET Handle)
{
    PSOCKET_INFORMATION Socket;
    MSAFD_CALL Call;

    if (Handle == INVALID_SOCKET)
        return NULL;
    EnterCriticalSection(&SocketListLock);
    Socket = FindSocket(Handle);
    LeaveCriticalSection(&SocketListLock);
    if (Socket || MsafdBeginCall(&Call) != NO_ERROR)
        return Socket;

    if (AdoptSocket(&Call, Handle, NULL, &Socket) != NO_ERROR)
        Socket = NULL;
    MsafdEndCall(&Call);
    return Socket;
}

PSOCKET_INFORMATION
SockFindAndReferenceSocket(SOCKET Handle)
{
    PSOCKET_INFORMATION Socket;

    EnterCriticalSection(&SocketListLock);
    Socket = FindSocket(Handle);
    if (Socket)
        InterlockedIncrement(&Socket->RefCount);
    LeaveCriticalSection(&SocketListLock);
    return Socket;
}

PSOCKET_INFORMATION
MsafdReferenceSocket(
    _In_ SOCKET Handle)
{
    PSOCKET_INFORMATION Socket = SockFindAndReferenceSocket(Handle);

    return Socket || !GetSocketStructure(Handle) ? Socket : SockFindAndReferenceSocket(Handle);
}

SOCKET
WSPAPI
WSPSocket(
    _In_ INT AddressFamily,
    _In_ INT SocketType,
    _In_ INT Protocol,
    _In_ LPWSAPROTOCOL_INFOW lpProtocolInfo,
    _In_ GROUP g,
    _In_ DWORD dwFlags,
    _Out_ LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = NULL;
    MSAFD_CALL Call;
    SOCKET Handle = INVALID_SOCKET;
    INT Error;

    if (!lpProtocolInfo)
    {
        MsafdReturn(WSAEINVAL, lpErrno);
        return INVALID_SOCKET;
    }
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
    {
        MsafdReturn(Error, lpErrno);
        return INVALID_SOCKET;
    }

    if (lpProtocolInfo->dwServiceFlags3 && lpProtocolInfo->dwServiceFlags4)
        Error = AdoptSocket(&Call, (SOCKET)lpProtocolInfo->dwServiceFlags4, lpProtocolInfo, &Socket);
    else
        Error = MsafdCreateSocket(&Call, AddressFamily, SocketType, Protocol, lpProtocolInfo, g, dwFlags, &Socket);
    if (Error == NO_ERROR)
    {
        Handle = Socket->Handle;
        Error = MsafdAnnounceSocket(Socket);
        if (Error != NO_ERROR)
            MsafdCloseSocket(&Call, Socket);
    }
    MsafdEndCall(&Call);
    return MsafdReturn(Error, lpErrno) == NO_ERROR ? Handle : INVALID_SOCKET;
}

/* The new handle takes the state of the socket from the driver when the other process uses it */
INT
WSPAPI
WSPDuplicateSocket(
    SOCKET Handle,
    DWORD dwProcessId,
    LPWSAPROTOCOL_INFOW lpProtocolInfo,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    WSAPROTOCOL_INFOW Info;
    HANDLE Process, Copy;
    MSAFD_CALL Call;
    INT Error;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (!lpProtocolInfo)
        return MsafdReturn(WSAEFAULT, lpErrno);
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return MsafdReturn(Error, lpErrno);
    Error = MsafdStoreContext(&Call, Socket);
    MsafdEndCall(&Call);
    if (Error != NO_ERROR)
        return MsafdReturn(Error, lpErrno);

    Process = OpenProcess(PROCESS_DUP_HANDLE, FALSE, dwProcessId);
    if (!Process)
        return MsafdReturn(WSAEINVAL, lpErrno);
    if (DuplicateHandle(GetCurrentProcess(), (HANDLE)Handle, Process, &Copy, 0, TRUE, DUPLICATE_SAME_ACCESS))
    {
        Info = Socket->ProtocolInfo;
        Info.iAddressFamily = Socket->SharedData->AddressFamily;
        Info.iSocketType = Socket->SharedData->SocketType;
        Info.iProtocol = Socket->SharedData->Protocol;
        Info.dwServiceFlags3 = HandleToUlong(Copy);
        Info.dwServiceFlags4 = HandleToUlong(Copy);
        Error = MsafdCopy(lpProtocolInfo, &Info, sizeof(Info));
        if (Error != NO_ERROR)
            DuplicateHandle(Process, Copy, NULL, NULL, 0, FALSE, DUPLICATE_CLOSE_SOURCE);
    }
    else
    {
        Error = WSAEMFILE;
    }
    NtClose(Process);
    return MsafdReturn(Error, lpErrno);
}

/* The endpoint stays connected as long as another process or another handle holds it */
static BOOLEAN
HasOtherHolders(
    _In_ PSOCKET_INFORMATION Socket)
{
    OBJECT_BASIC_INFORMATION Information;
    ULONG Length;

    return NT_SUCCESS(NtQueryObject((HANDLE)Socket->Handle, ObjectBasicInformation, &Information, sizeof(Information), &Length))
           && Information.HandleCount > 1;
}

/* Says whether the data did not get out in time, or returns an error when the caller would have to wait */
static INT
WaitForSends(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Out_ PBOOLEAN Late)
{
    LONG Left = Socket->SharedData->LingerData.l_linger * 1000;
    LONG Next = FIRST_LINGER_SLEEP;
    LARGE_INTEGER Sends;

    *Late = TRUE;
    while (Left > 0)
    {
        if (MsafdGetInformation(Call, Socket, AFD_INFO_SENDS_IN_PROGRESS, &Sends) != NO_ERROR)
            return NO_ERROR;
        if (!Sends.u.LowPart)
        {
            *Late = FALSE;
            return NO_ERROR;
        }
        if (Socket->SharedData->NonBlocking)
            return WSAEWOULDBLOCK;
        Sleep(Next);
        Left -= Next;
        Next = min(min(Next * 2, LONGEST_LINGER_SLEEP), Left);
    }
    return NO_ERROR;
}

/* The driver ends the connection when the last handle goes: gracefully, or with a reset if the program leaves data behind. Only a
   program that wants to linger may decide for the reset itself */
static INT
DisconnectForClose(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket)
{
    AFD_DISCONNECT_INFO Info = { AFD_DISCONNECT_ABORT };
    NTSTATUS Status;
    BOOLEAN Late;
    INT Error;

    if (!Socket->SharedData->LingerData.l_onoff || Socket->SharedData->SendShutdown || MsafdIsConnectionless(Socket) ||
        HasOtherHolders(Socket))
        return NO_ERROR;
    Error = WaitForSends(Call, Socket, &Late);
    if (Error != NO_ERROR || !Late)
        return Error;
    Status = MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_DISCONNECT, &Info, sizeof(Info), NULL, 0, NULL);
    return Status == STATUS_DEVICE_NOT_READY ? WSAEWOULDBLOCK : NO_ERROR;
}

INT
MsafdCloseSocket(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket)
{
    BOOLEAN Alerts = Call->NoAlerts;
    SOCKET_STATE State;
    INT Error = NO_ERROR;

    EnterCriticalSection(&Socket->Lock);
    State = Socket->SharedData->State;
    Socket->SharedData->State = SocketClosed;
    LeaveCriticalSection(&Socket->Lock);
    if (State == SocketClosed)
        return WSAENOTSOCK;

    Call->NoAlerts = TRUE;
    if (State == SocketConnected)
        Error = DisconnectForClose(Call, Socket);
    Call->NoAlerts = Alerts;

    EnterCriticalSection(&Socket->Lock);
    if (Error != NO_ERROR)
    {
        Socket->SharedData->State = State;
        LeaveCriticalSection(&Socket->Lock);
        return Error;
    }
    Socket->SharedData->AsyncDisabledEvents = -1;
    ReleaseHelper(Socket);
    LeaveCriticalSection(&Socket->Lock);

    /* The value of the handle may be given out again at once */
    EnterCriticalSection(&SocketListLock);
    RemoveSocket(Socket);
    NtClose((HANDLE)Socket->Handle);
    LeaveCriticalSection(&SocketListLock);
    SockDereferenceSocket(Socket);
    return NO_ERROR;
}

INT
WSPAPI
WSPCloseSocket(
    SOCKET Handle,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = MsafdReferenceSocket(Handle);
    MSAFD_CALL Call;
    ULONG Attempt;
    INT Error;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    Error = MsafdBeginCall(&Call);
    for (Attempt = 1; Error != NO_ERROR && Attempt < CLOSE_ATTEMPTS; Attempt++)
    {
        Sleep(10);
        Error = MsafdBeginCall(&Call);
    }
    if (Error == NO_ERROR)
    {
        Error = MsafdCloseSocket(&Call, Socket);
        MsafdEndCall(&Call);
    }
    SockDereferenceSocket(Socket);
    return MsafdReturn(Error, lpErrno);
}

VOID
MsafdCloseAllSockets(VOID)
{
    PSOCKET_INFORMATION Socket;
    SOCKET *Handles;
    ULONG Count = 0, Index = 0;

    EnterCriticalSection(&SocketListLock);
    for (Socket = SocketListHead; Socket; Socket = Socket->NextSocket)
        Count++;
    Handles = Count ? HeapAlloc(GlobalHeap, 0, Count * sizeof(*Handles)) : NULL;
    for (Socket = SocketListHead; Handles && Socket; Socket = Socket->NextSocket)
        Handles[Index++] = Socket->Handle;
    LeaveCriticalSection(&SocketListLock);

    while (Index)
        WSPCloseSocket(Handles[--Index], NULL);
    HeapFree(GlobalHeap, 0, Handles);
}
