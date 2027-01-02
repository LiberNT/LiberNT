/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Giving a socket its local address and letting it listen there
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"
#include "bindcheck.h"
#include <ntsecapi.h>

#define FIRST_RANDOM_PORT 49152
#define RANDOM_PORT_ATTEMPTS 16

/* The helper names the shortest and the longest address of the family; what is longer is cut */
static BOOLEAN
LimitNameLength(
    _In_ PSOCKET_INFORMATION Socket,
    _In_opt_ const SOCKADDR *Name,
    _Inout_ PINT NameLength)
{
    if (!Name || *NameLength < Socket->HelperData->MinWSAddressLength || *NameLength < (INT)sizeof(Name->sa_family))
        return FALSE;
    *NameLength = min(*NameLength, min(Socket->HelperData->MaxWSAddressLength, (INT)sizeof(SOCKADDR_STORAGE)));
    return TRUE;
}

INT
MsafdCopyName(
    _In_ PSOCKET_INFORMATION Socket,
    _Out_ PSOCKADDR_STORAGE Copy,
    _In_reads_bytes_opt_(*NameLength) const SOCKADDR *Name,
    _Inout_ PINT NameLength)
{
    RtlZeroMemory(Copy, sizeof(*Copy));
    return LimitNameLength(Socket, Name, NameLength) ? MsafdCopy(Copy, Name, *NameLength) : WSAEFAULT;
}

static ULONG
ChooseShareType(
    _In_ PSOCK_SHARED_INFO Shared,
    _In_ const SOCKADDR_INFO *Info)
{
    if (Shared->ExclusiveAddressUse)
        return AFD_SHARE_EXCLUSIVE;
    if (Shared->ReuseAddresses)
        return AFD_SHARE_REUSE;
    return Info->EndpointInfo == SockaddrEndpointInfoWildcard ? AFD_SHARE_WILDCARD : AFD_SHARE_UNIQUE;
}

/* An IPv6 socket without IPV6_V6ONLY receives IPv4 too when its address leaves room for it */
static BOOLEAN
IsDualStack(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ const SOCKADDR *Name,
    _In_ INT NameLength,
    _In_ const SOCKADDR_INFO *Info)
{
    DWORD V6Only = TRUE;
    INT Length = sizeof(V6Only);

    if (Name->sa_family != AF_INET6 || NameLength < (INT)sizeof(SOCKADDR_IN6))
        return FALSE;
    if (Info->AddressInfo != SockaddrAddressInfoWildcard && !IN6_IS_ADDR_V4MAPPED(&((const SOCKADDR_IN6 *)Name)->sin6_addr))
        return FALSE;
    return Socket->HelperData->WSHGetSocketInformation(Socket->HelperContext, Socket->Handle, Socket->TdiAddressHandle,
                                                       Socket->TdiConnectionHandle, IPPROTO_IPV6, IPV6_V6ONLY, (PCHAR)&V6Only,
                                                       &Length) == NO_ERROR && !V6Only;
}

static NTSTATUS
SendBind(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PAFD_BIND_DATA Data,
    _In_ ULONG Size,
    _In_ USHORT Port,
    _Out_ PHANDLE AddressHandle)
{
    PTA_ADDRESS First = Data->Address.Address, Second;

    if (Port)
        *(UNALIGNED USHORT *)First->Address = Port;
    if (Data->Address.TAAddressCount == 2)
    {
        Second = (PTA_ADDRESS)(First->Address + First->AddressLength);
        RtlCopyMemory(Second->Address, First->Address, sizeof(Port));
    }
    return MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_BIND, Data, Size, Data, Size, (PULONG_PTR)AddressHandle);
}

static NTSTATUS
BindToRandomPort(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PAFD_BIND_DATA Data,
    _In_ ULONG Size,
    _Out_ PHANDLE AddressHandle)
{
    NTSTATUS Status = STATUS_SHARING_VIOLATION;
    USHORT Random;
    ULONG Attempt;

    for (Attempt = 0; Attempt < RANDOM_PORT_ATTEMPTS && RtlGenRandom(&Random, sizeof(Random)); Attempt++)
    {
        Random = (USHORT)(FIRST_RANDOM_PORT + Random % (MAXUSHORT - FIRST_RANDOM_PORT + 1));
        Status = SendBind(Call, Socket, Data, Size, RtlUshortByteSwap(Random), AddressHandle);
        if (Status != STATUS_ADDRESS_ALREADY_EXISTS && Status != STATUS_SHARING_VIOLATION)
            return Status;
    }
    *(UNALIGNED USHORT *)Data->Address.Address[0].Address = 0;
    return SendBind(Call, Socket, Data, Size, 0, AddressHandle);
}

INT
MsafdBind(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_reads_bytes_(NameLength) const SOCKADDR *Name,
    _In_ INT NameLength)
{
    ULONG DataLength = NameLength - sizeof(Name->sa_family), Size;
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    PTA_ADDRESS Address;
    PAFD_BIND_DATA Data;
    SOCKADDR_INFO Info;
    HANDLE Handle;
    NTSTATUS Status;
    INT Error;

    Error = MsafdCheckBindFamily(Socket, Name);
    if (Error == NO_ERROR)
        Error = Socket->HelperData->WSHGetSockaddrType((PSOCKADDR)Name, NameLength, &Info);
    if (Error != NO_ERROR)
        return Error;
    if (Info.AddressInfo == SockaddrAddressInfoBroadcast && !Shared->Broadcast)
        return WSAEADDRNOTAVAIL;

    Size = FIELD_OFFSET(AFD_BIND_DATA, Address.Address[0].Address) + DataLength;
    if (IsDualStack(Socket, Name, NameLength, &Info))
        Size += FIELD_OFFSET(TA_ADDRESS, Address) + TDI_ADDRESS_LENGTH_IP;
    Data = HeapAlloc(GlobalHeap, HEAP_ZERO_MEMORY, max(Size, sizeof(*Data)));
    if (!Data)
        return WSAENOBUFS;

    Data->ShareType = ChooseShareType(Shared, &Info);
    Data->Address.TAAddressCount = 1;
    Address = Data->Address.Address;
    Address->AddressLength = (USHORT)DataLength;
    Address->AddressType = Name->sa_family;
    RtlCopyMemory(Address->Address, Name->sa_data, DataLength);
    if (Size > FIELD_OFFSET(AFD_BIND_DATA, Address.Address[0].Address) + DataLength)
    {
        Data->Address.TAAddressCount = 2;
        Address = (PTA_ADDRESS)(Address->Address + DataLength);
        Address->AddressLength = TDI_ADDRESS_LENGTH_IP;
        Address->AddressType = TDI_ADDRESS_TYPE_IP;
    }
    Size = max(Size, sizeof(*Data));

    if (Socket->RandomizePort && (Name->sa_family == AF_INET || Name->sa_family == AF_INET6)
        && !((const SOCKADDR_IN *)Name)->sin_port)
        Status = BindToRandomPort(Call, Socket, Data, Size, &Handle);
    else
        Status = SendBind(Call, Socket, Data, Size, 0, &Handle);
    HeapFree(GlobalHeap, 0, Data);

    Error = Status == STATUS_SUCCESS ? NO_ERROR : TranslateNtStatusError(Status);
    Shared->SocketLastError = Error;
    if (Error != NO_ERROR)
        return Error;

    Handle = InterlockedExchangePointer(&Socket->TdiAddressHandle, Handle);
    if (Handle)
        NtClose(Handle);
    Error = MsafdNotifyHelper(Socket, WSH_NOTIFY_BIND);
    if (Error != NO_ERROR)
        return Error;
    Shared->State = SocketBound;
    return MsafdStoreContext(Call, Socket);
}

INT
MsafdBindToWildcard(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket)
{
    SOCKADDR_STORAGE Name;
    INT Length = min(Socket->HelperData->MaxWSAddressLength, (INT)sizeof(Name));
    INT Error;

    RtlZeroMemory(&Name, sizeof(Name));
    Error = Socket->HelperData->WSHGetWildcardSockaddr(Socket->HelperContext, (PSOCKADDR)&Name, &Length);
    return Error == NO_ERROR ? MsafdBind(Call, Socket, (PSOCKADDR)&Name, Length) : Error;
}

INT
WSPAPI
WSPBind(
    SOCKET Handle,
    const SOCKADDR *SocketAddress,
    INT SocketAddressLength,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    SOCKADDR_STORAGE Name = { 0 };
    MSAFD_CALL Call;
    INT Error;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (Socket->SharedData->State != SocketOpen)
        return MsafdReturn(WSAEINVAL, lpErrno);
    if (!LimitNameLength(Socket, SocketAddress, &SocketAddressLength))
        return MsafdReturn(WSAEFAULT, lpErrno);
    /* This is the only call that raises the exception of a bad pointer */
    RtlCopyMemory(&Name, SocketAddress, SocketAddressLength);
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return MsafdReturn(Error, lpErrno);

    EnterCriticalSection(&Socket->Lock);
    if (Socket->SharedData->State == SocketOpen)
        Error = MsafdBind(&Call, Socket, (PSOCKADDR)&Name, SocketAddressLength);
    else
        Error = WSAEINVAL;
    LeaveCriticalSection(&Socket->Lock);
    MsafdEndCall(&Call);
    return MsafdReturn(Error, lpErrno);
}

static INT
ListenOnSocket(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ INT Backlog)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    AFD_LISTEN_DATA Data;
    NTSTATUS Status;
    INT Error;

    if (Shared->Listening)
        return NO_ERROR;
    if (MsafdDriverConnected(Call, Socket))
        return WSAEISCONN;
    if (Shared->State != SocketBound)
        return WSAEINVAL;

    RtlZeroMemory(&Data, sizeof(Data));
    Data.UseDelayedAcceptance = Shared->UseDelayedAcceptance;
    Data.Backlog = Backlog;
    Status = MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_START_LISTEN, &Data, sizeof(Data), NULL, 0, NULL);
    Error = Status == STATUS_SUCCESS ? NO_ERROR : TranslateNtStatusError(Status);
    Shared->SocketLastError = Error;
    if (Error == NO_ERROR)
        Error = MsafdNotifyHelper(Socket, WSH_NOTIFY_LISTEN);
    if (Error != NO_ERROR)
        return Error;
    Shared->Listening = TRUE;
    return MsafdStoreContext(Call, Socket);
}

INT
WSPAPI
WSPListen(
    SOCKET Handle,
    INT Backlog,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    MSAFD_CALL Call;
    INT Error;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (MsafdIsConnectionless(Socket))
        return MsafdReturn(WSAEOPNOTSUPP, lpErrno);
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return MsafdReturn(Error, lpErrno);

    EnterCriticalSection(&Socket->Lock);
    Error = ListenOnSocket(&Call, Socket, Backlog);
    LeaveCriticalSection(&Socket->Lock);
    MsafdEndCall(&Call);
    return MsafdReturn(Error, lpErrno);
}
