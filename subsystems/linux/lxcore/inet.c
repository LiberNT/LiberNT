/*
 * PROJECT:     LiberNT Linux Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Linux IPv4 and IPv6 sockets on AFD endpoints
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lxcore.h"
#include <windef.h>
#define _INC_WINDOWS
#include <winsock2.h>
#include <tdi.h>
#include <tdiinfo.h>
#include <tcpioctl.h>
#include <libernt/drivers/afd/shared.h>

#define NDEBUG
#include <debug.h>

#define LX_INET_CREATED     0
#define LX_INET_BOUND       1
#define LX_INET_LISTENING   2
#define LX_INET_CONNECTING  3
#define LX_INET_CONNECTED   4

#define LX_TCP_ESTABLISHED      1
#define LX_TCP_SYN_SENT         2
#define LX_TCP_CLOSE            7
#define LX_TCP_LISTEN           10
#define LX_TCP_INFO_SIZE        104
#define LX_TCP_INFO_SND_MSS     16
#define LX_TCP_INFO_RCV_MSS     20
#define LX_TCP_INFO_ADVMSS      84

#define LX_INET_CHUNK       65536
#define LX_INET_GATE_HELD   0x80000000
#define LX_INET_BUFFER      212992
#define LX_INET_OPTIONS     24
#define LX_INET_EVENTS      (AFD_EVENT_RECEIVE | AFD_EVENT_OOB_RECEIVE | AFD_EVENT_SEND | AFD_EVENT_DISCONNECT | \
                             AFD_EVENT_ABORT | AFD_EVENT_CLOSE | AFD_EVENT_CONNECT | AFD_EVENT_ACCEPT | \
                             AFD_EVENT_CONNECT_FAIL)

typedef struct _LX_INET_OPTION
{
    ULONG Level;
    ULONG Name;
    LONG Value;
} LX_INET_OPTION, *PLX_INET_OPTION;

typedef struct _LX_INET_SOCKET
{
    volatile LONG RefCount;
    KEVENT Lock;
    KEVENT ReceiveGate;
    EX_RUNDOWN_REF EndpointRundown;
    HANDLE Handle;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    ULONG Family;
    ULONG Type;
    ULONG Protocol;
    volatile ULONG State;
    BOOLEAN Closing;
    BOOLEAN ShutRead;
    BOOLEAN ShutWrite;
    BOOLEAN ReuseAddress;
    BOOLEAN PeerValid;
    BOOLEAN PeerLoopbackV6;
    BOOLEAN V6Only;
    MP_POLICY *MptcpPolicy;
    BOOLEAN MptcpUserspace;
    /* User files pin the netns. Namespace-owned listeners must never pin it. */
    PLX_NS MptcpNetNs;
    BOOLEAN JoinOnly;
    LX_SOCKADDR_IN6 Peer6;
    volatile LONG Error;
    ULONG PeerAddress;
    USHORT PeerPort;
    ULONG BoundAddress;
    ULONG BoundIndex;
    LONG64 RecvTimeout;
    LONG64 SendTimeout;
    ULONG OptionCount;
    LX_INET_OPTION Options[LX_INET_OPTIONS];
    LX_POLL_HEAD Poll;
    KSPIN_LOCK SelectLock;
    UCHAR Watching[AFD_MAX_EVENT];
    UCHAR ConnectBuffer[FIELD_OFFSET(AFD_CONNECT_INFO, RemoteAddress) + sizeof(TA_IP6_ADDRESS)];
    ULONG64 Ino;
    LIST_ENTRY BoundLink;
    USHORT BoundPort;
    ULONG QueuedAtConnect;
    ULONG SourceAddress;
    BOOLEAN PortLocked;
    LIST_ENTRY Carried;
    ULONG CarriedBytes;
} LX_INET_SOCKET, *PLX_INET_SOCKET;

typedef struct _LX_INET_CARRIED
{
    LIST_ENTRY Link;
    TA_IP_ADDRESS Source;
    ULONG Length;
    UCHAR Data[ANYSIZE_ARRAY];
} LX_INET_CARRIED, *PLX_INET_CARRIED;

typedef struct _LX_INET_WORK
{
    WORK_QUEUE_ITEM Item;
    PLX_INET_SOCKET Socket;
} LX_INET_WORK, *PLX_INET_WORK;

typedef struct _LX_INET_SELECT
{
    PLX_INET_SOCKET Socket;
    ULONG Mask;
    AFD_POLL_INFO Info;
} LX_INET_SELECT, *PLX_INET_SELECT;

static volatile LONG64 LxInetInode = 0x400000;
static LIST_ENTRY LxInetBound;
static FAST_MUTEX LxInetBoundLock;

VOID
LxInetInitialize(VOID)
{
    InitializeListHead(&LxInetBound);
    ExInitializeFastMutex(&LxInetBoundLock);
}

/* Datagram sockets on one port collide when their addresses overlap, unless both asked to share; the stack below sees only equal addresses */
static
BOOLEAN
LxInetClaimPort(
    _In_ struct _LX_INET_SOCKET *Socket,
    _In_ ULONG Address,
    _In_ USHORT Port);

static
VOID
LxInetReleasePort(
    _In_ struct _LX_INET_SOCKET *Socket);

static PLX_INET_OPTION LxInetFindOption(_In_ PLX_INET_SOCKET Socket, _In_ ULONG Level, _In_ ULONG Name);
static LONG64 LxInetRead(_In_ PLX_FILE File, _In_ ULONG64 Buffer, _In_ ULONG64 Length, _Inout_opt_ PLONG64 Offset);
static LONG64 LxInetWrite(_In_ PLX_FILE File, _In_ ULONG64 Buffer, _In_ ULONG64 Length, _Inout_opt_ PLONG64 Offset);
static LONG64 LxInetIoctl(_In_ PLX_FILE File, _In_ ULONG Request, _In_ ULONG64 Argument);
static ULONG LxInetPoll(_In_ PLX_FILE File, _In_opt_ PLX_POLL_ENTRY Entry);
static BOOLEAN LxInetFromPeer(_In_ PLX_INET_SOCKET Socket, _In_ PTA_IP_ADDRESS Source);
static BOOLEAN LxInetSiftQueue(_In_ PLX_FILE File, _In_ PLX_INET_SOCKET Socket);
static LONG LxInetTakeError(_In_ PLX_FILE File, _In_ PLX_INET_SOCKET Socket);
static LONG LxInetStat(_In_ PLX_FILE File, _Out_ PLX_STAT Stat);
static VOID LxInetRelease(_In_ PLX_FILE File);

static const LX_FILE_OPS LxInetOps =
{
    LxInetRead, LxInetWrite, LxInetIoctl, LxInetPoll, LxInetStat, NULL, NULL, NULL, LxInetRelease
};

static
VOID
LxInetLock(
    _In_ PLX_INET_SOCKET Socket)
{
    KeWaitForSingleObject(&Socket->Lock, Executive, KernelMode, FALSE, NULL);
}

static
VOID
LxInetUnlock(
    _In_ PLX_INET_SOCKET Socket)
{
    KeSetEvent(&Socket->Lock, IO_NO_INCREMENT, FALSE);
}

static
VOID
LxInetReference(
    _In_ PLX_INET_SOCKET Socket)
{
    InterlockedIncrement(&Socket->RefCount);
}

static
VOID
LxInetDereference(
    _In_ PLX_INET_SOCKET Socket)
{
    if (InterlockedDecrement(&Socket->RefCount) != 0)
        return;
    if (Socket->FileObject != NULL)
        ObDereferenceObject(Socket->FileObject);
    MpPolicyRelease(Socket->MptcpPolicy);
    LxFree(Socket);
}

static
LONG
LxInetErrno(
    _In_ NTSTATUS Status)
{
    switch (Status)
    {
        case STATUS_CANT_WAIT:
            return LX_EAGAIN;
        case STATUS_CONNECTION_REFUSED:
        case STATUS_PORT_UNREACHABLE:
            return LX_ECONNREFUSED;
        case STATUS_IO_TIMEOUT:
            return LX_ETIMEDOUT;
        case STATUS_NETWORK_UNREACHABLE:
            return LX_ENETUNREACH;
        case STATUS_HOST_UNREACHABLE:
        case STATUS_PROTOCOL_UNREACHABLE:
            return LX_EHOSTUNREACH;
        case STATUS_CONNECTION_RESET:
        case STATUS_REMOTE_DISCONNECT:
            return LX_ECONNRESET;
        case STATUS_CONNECTION_ABORTED:
        case STATUS_LOCAL_DISCONNECT:
            return LX_ECONNABORTED;
        case STATUS_ADDRESS_ALREADY_EXISTS:
        case STATUS_ADDRESS_ALREADY_ASSOCIATED:
        case STATUS_SHARING_VIOLATION:
            return LX_EADDRINUSE;
        case STATUS_INVALID_ADDRESS_COMPONENT:
        case STATUS_INVALID_ADDRESS:
            return LX_EADDRNOTAVAIL;
        case STATUS_INVALID_CONNECTION:
            return LX_ENOTCONN;
        case STATUS_GRACEFUL_DISCONNECT:
        case STATUS_PIPE_DISCONNECTED:
            return LX_EPIPE;
        default:
            return LxStatusToErrno(Status);
    }
}

/* Holds the socket's NT endpoint in place; fails only once the socket is closing */
static
BOOLEAN
LxInetEndpointEnter(
    _In_ PLX_INET_SOCKET Socket)
{
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    while (!ExAcquireRundownProtection(&Socket->EndpointRundown))
    {
        if (Socket->Closing)
            return FALSE;
        LxInetLock(Socket);
        LxInetUnlock(Socket);
    }
    return TRUE;
}

static
VOID
LxInetEndpointLeave(
    _In_ PLX_INET_SOCKET Socket)
{
    ExReleaseRundownProtection(&Socket->EndpointRundown);
}

static
NTSTATUS
LxAfdIoctlHandle(
    _In_ HANDLE Handle,
    _In_ ULONG Code,
    _In_opt_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_opt_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_opt_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    Iosb.Information = 0;
    Status = ZwDeviceIoControlFile(Handle, NULL, NULL, NULL, &Iosb, Code, Input, InputLength, Output, OutputLength);
    if (Status == STATUS_PENDING)
        Status = Iosb.Status;
    if (Information != NULL)
        *Information = Iosb.Information;
    return Status;
}

static
NTSTATUS
LxAfdIoctl(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Code,
    _In_opt_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_opt_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_opt_ PULONG_PTR Information)
{
    NTSTATUS Status;

    if (!LxInetEndpointEnter(Socket))
    {
        if (Information != NULL)
            *Information = 0;
        return STATUS_FILE_CLOSED;
    }
    Status = LxAfdIoctlHandle(Socket->Handle, Code, Input, InputLength, Output, OutputLength, Information);
    LxInetEndpointLeave(Socket);
    return Status;
}

static
BOOLEAN
LxInetStream6(
    _In_ PLX_INET_SOCKET Socket)
{
    return Socket->Family == LX_AF_INET6 && Socket->Type == LX_SOCK_STREAM;
}

static
NTSTATUS
LxAfdCreate(
    _In_ PLX_INET_SOCKET Socket,
    _Out_ PHANDLE Handle)
{
    static const WCHAR Endpoint[] = L"\\Device\\Afd\\Endpoint";
    ULONG Type = Socket->Type;
    BOOLEAN Native6 = LxInetStream6(Socket);
    BOOLEAN Multipath = Socket->Protocol == LX_IPPROTO_MPTCP;
    PCWSTR Transport = (Type == LX_SOCK_DGRAM) ? L"\\Device\\Udp" :
                        (Native6 ? (Multipath ? L"\\Device\\Tcp6\\262" : L"\\Device\\Tcp6") :
                                   (Multipath ? L"\\Device\\Tcp\\262" : L"\\Device\\Tcp"));
    ULONG TransportBytes = (ULONG)(wcslen(Transport) * sizeof(WCHAR));
    ULONG ValueLength = FIELD_OFFSET(AFD_CREATE_PACKET, TransportName) + TransportBytes + sizeof(WCHAR);
    ULONG EaLength = FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + AFD_PACKET_COMMAND_LENGTH + 1 + ValueLength;
    PFILE_FULL_EA_INFORMATION Ea;
    PAFD_CREATE_PACKET Packet;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    Ea = LxAlloc(EaLength);
    if (Ea == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Ea->EaNameLength = AFD_PACKET_COMMAND_LENGTH;
    Ea->EaValueLength = (USHORT)ValueLength;
    RtlCopyMemory(Ea->EaName, AfdCommand, AFD_PACKET_COMMAND_LENGTH + 1);
    Packet = (PAFD_CREATE_PACKET)(Ea->EaName + AFD_PACKET_COMMAND_LENGTH + 1);
    Packet->EndpointFlags = (Type == LX_SOCK_STREAM) ? 0 : (AFD_ENDPOINT_CONNECTIONLESS | AFD_ENDPOINT_MESSAGE_ORIENTED);
    Packet->GroupID = 0;
    Packet->AddressFamily = Native6 ? AF_INET6 : AF_INET;
    Packet->SocketType = (Type == LX_SOCK_STREAM) ? 1 : 2;
    Packet->Protocol = Socket->Protocol;
    Packet->SizeOfTransportName = TransportBytes;
    RtlCopyMemory(Packet->TransportName, Transport, TransportBytes + sizeof(WCHAR));

    RtlInitUnicodeString(&Name, Endpoint);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(Handle,
                          GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE,
                          &ObjectAttributes,
                          &Iosb,
                          NULL,
                          0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE,
                          FILE_OPEN_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT,
                          Ea,
                          EaLength);
    LxFree(Ea);
    return Status;
}

static
NTSTATUS
LxAfdOpenEndpoint(
    _In_ PLX_INET_SOCKET Socket,
    _Out_ PHANDLE Handle,
    _Out_ PFILE_OBJECT *FileObject)
{
    AFD_INFO Info;
    NTSTATUS Status;

    *Handle = NULL;
    *FileObject = NULL;
    Status = LxAfdCreate(Socket, Handle);
    if (!NT_SUCCESS(Status))
    {
        *Handle = NULL;
        return Status;
    }
    Status = ObReferenceObjectByHandle(*Handle, 0, *IoFileObjectType, KernelMode, (PVOID*)FileObject, NULL);
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(&Info, sizeof(Info));
        Info.InformationClass = AFD_INFO_BLOCKING_MODE;
        Info.Information.Boolean = TRUE;
        Status = LxAfdIoctlHandle(*Handle, IOCTL_AFD_SET_INFO, &Info, sizeof(Info), NULL, 0, NULL);
    }
    if (!NT_SUCCESS(Status))
    {
        if (*FileObject != NULL)
            ObDereferenceObject(*FileObject);
        ZwClose(*Handle);
        *Handle = NULL;
        *FileObject = NULL;
    }
    return Status;
}

static
PLX_INET_SOCKET
LxInetCreate(
    _In_ ULONG Family,
    _In_ ULONG Type,
    _In_ ULONG Protocol,
    _Out_ PLONG Error)
{
    PLX_INET_SOCKET Socket = LxAlloc(sizeof(*Socket));
    NTSTATUS Status;

    if (Socket == NULL)
    {
        *Error = -LX_ENOMEM;
        return NULL;
    }

    Socket->RefCount = 1;
    InitializeListHead(&Socket->BoundLink);
    InitializeListHead(&Socket->Carried);
    KeInitializeEvent(&Socket->Lock, SynchronizationEvent, TRUE);
    KeInitializeEvent(&Socket->ReceiveGate, SynchronizationEvent, TRUE);
    ExInitializeRundownProtection(&Socket->EndpointRundown);
    KeInitializeSpinLock(&Socket->SelectLock);
    LxPollHeadInit(&Socket->Poll);
    Socket->Family = Family;
    Socket->Type = Type;
    Socket->Protocol = Protocol;
    Socket->Ino = (ULONG64)InterlockedIncrement64(&LxInetInode);

    Status = LxAfdOpenEndpoint(Socket, &Socket->Handle, &Socket->FileObject);
    if (NT_SUCCESS(Status))
        Socket->DeviceObject = IoGetRelatedDeviceObject(Socket->FileObject);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Linux socket cannot open an AFD endpoint: 0x%08lx\n", Status);
        LxInetDereference(Socket);
        *Error = (Status == STATUS_OBJECT_NAME_NOT_FOUND) ? -LX_EAFNOSUPPORT : -LxInetErrno(Status);
        return NULL;
    }
    *Error = 0;
    return Socket;
}

static
PLX_FILE
LxInetFileCreate(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Flags)
{
    PLX_FILE File = LxFileAlloc(&LxInetOps, LX_O_RDWR | (Flags & LX_O_NONBLOCK), LX_S_IFSOCK);

    if (File == NULL)
        return NULL;
    File->Object = Socket;
    File->Ino = Socket->Ino;
    File->Path = LxStrPrintf("socket:[%llu]", Socket->Ino);
    return File;
}

static
VOID
LxInetSetAddress(
    _Out_ PTA_IP_ADDRESS Target,
    _In_ ULONG Address,
    _In_ USHORT Port)
{
    RtlZeroMemory(Target, sizeof(*Target));
    Target->TAAddressCount = 1;
    Target->Address[0].AddressLength = TDI_ADDRESS_LENGTH_IP;
    Target->Address[0].AddressType = TDI_ADDRESS_TYPE_IP;
    Target->Address[0].Address[0].sin_port = Port;
    Target->Address[0].Address[0].in_addr = Address;
}

static
VOID
LxInetSetStreamAddress(
    _In_ PLX_INET_SOCKET Socket,
    _Out_ PTRANSPORT_ADDRESS Target,
    _In_ ULONG Address,
    _In_ USHORT Port,
    _In_opt_ const LX_SOCKADDR_IN6 *Address6)
{
    PTA_IP6_ADDRESS Ta = (PTA_IP6_ADDRESS)Target;
    PTDI_ADDRESS_IP6 Ip = &Ta->Address[0].Address[0];

    if (!LxInetStream6(Socket))
    {
        LxInetSetAddress((PTA_IP_ADDRESS)Target, Address, Port);
        return;
    }
    RtlZeroMemory(Ta, sizeof(*Ta));
    Ta->TAAddressCount = 1;
    Ta->Address[0].AddressLength = TDI_ADDRESS_LENGTH_IP6;
    Ta->Address[0].AddressType = TDI_ADDRESS_TYPE_IP6;
    Ip->sin6_port = Port;
    if (Address6 != NULL)
    {
        ASSERT(Address6->Family == LX_AF_INET6);
        RtlCopyMemory(Ip->sin6_addr, Address6->Address, sizeof(Ip->sin6_addr));
        Ip->sin6_scope_id = Address6->ScopeId;
    }
}

static
VOID
LxInetReadAddress6(
    _In_ const TA_IP6_ADDRESS *Source,
    _Out_ PLX_SOCKADDR_IN6 Address)
{
    const TDI_ADDRESS_IP6 *Ip = &Source->Address[0].Address[0];

    RtlZeroMemory(Address, sizeof(*Address));
    Address->Family = LX_AF_INET6;
    if (Source->TAAddressCount && Source->Address[0].AddressType == TDI_ADDRESS_TYPE_IP6 &&
        Source->Address[0].AddressLength >= sizeof(*Ip))
    {
        Address->Port = Ip->sin6_port;
        RtlCopyMemory(Address->Address, Ip->sin6_addr, sizeof(Address->Address));
        Address->ScopeId = Ip->sin6_scope_id;
    }
}

static
LONG
LxInetParseAddress(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG64 UserAddress,
    _In_ ULONG Length,
    _In_ BOOLEAN Connect,
    _Out_ PULONG Address,
    _Out_ PUSHORT Port,
    _Out_ PBOOLEAN LoopbackV6,
    _Out_opt_ PLX_SOCKADDR_IN6 Address6)
{
    UCHAR Raw[sizeof(LX_SOCKADDR_IN6)];
    USHORT Family;
    LONG64 Result;

    *LoopbackV6 = FALSE;
    if (Length < sizeof(USHORT))
        return -LX_EINVAL;
    Result = LxCopyFromUser(Raw, UserAddress, min(Length, sizeof(Raw)));
    if (Result != 0)
        return (LONG)Result;
    Family = *(PUSHORT)Raw;

    if (Socket->Family == LX_AF_INET)
    {
        PLX_SOCKADDR_IN In = (PLX_SOCKADDR_IN)Raw;

        if (Length < sizeof(LX_SOCKADDR_IN))
            return -LX_EINVAL;
        if ((Family != LX_AF_INET) && !((Family == LX_AF_UNSPEC) && (Connect || (In->Address == 0))))
            return -LX_EAFNOSUPPORT;
        *Address = In->Address;
        *Port = In->Port;
        return 0;
    }
    else
    {
        PLX_SOCKADDR_IN6 In6 = (PLX_SOCKADDR_IN6)Raw;
        static const UCHAR Any[16] = { 0 };
        static const UCHAR Loopback[16] = { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,1 };
        static const UCHAR Mapped[12] = { 0,0,0,0, 0,0,0,0, 0,0,0xFF,0xFF };

        if (Length < 24)
            return -LX_EINVAL;
        if (Family != LX_AF_INET6)
            return -LX_EAFNOSUPPORT;
        *Port = In6->Port;
        if (Socket->Type == LX_SOCK_STREAM)
        {
            ASSERT(Address6 != NULL);
            *Address = 0;
            In6->FlowInfo = 0;
            if (Length < sizeof(*In6))
                In6->ScopeId = 0;
            *Address6 = *In6;
            return 0;
        }
        if (RtlCompareMemory(In6->Address, Any, 16) == 16)
            *Address = 0;
        else if (RtlCompareMemory(In6->Address, Loopback, 16) == 16)
        {
            *Address = 0x0100007F;
            *LoopbackV6 = TRUE;
        }
        else if (RtlCompareMemory(In6->Address, Mapped, 12) == 12)
            RtlCopyMemory(Address, In6->Address + 12, sizeof(ULONG));
        else
            return Connect ? -LX_ENETUNREACH : -LX_EADDRNOTAVAIL;
        return 0;
    }
}

static
ULONG
LxInetFormatAddress(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Address,
    _In_ USHORT Port,
    _In_ BOOLEAN LoopbackV6,
    _Out_writes_bytes_(sizeof(LX_SOCKADDR_IN6)) PUCHAR Buffer)
{
    RtlZeroMemory(Buffer, sizeof(LX_SOCKADDR_IN6));
    if (Socket->Family == LX_AF_INET)
    {
        PLX_SOCKADDR_IN In = (PLX_SOCKADDR_IN)Buffer;

        In->Family = LX_AF_INET;
        In->Port = Port;
        In->Address = Address;
        return sizeof(LX_SOCKADDR_IN);
    }
    else
    {
        PLX_SOCKADDR_IN6 In6 = (PLX_SOCKADDR_IN6)Buffer;

        In6->Family = LX_AF_INET6;
        In6->Port = Port;
        if (LoopbackV6 && (Address == 0x0100007F))
        {
            In6->Address[15] = 1;
        }
        else if (Address != 0)
        {
            In6->Address[10] = 0xFF;
            In6->Address[11] = 0xFF;
            RtlCopyMemory(In6->Address + 12, &Address, sizeof(ULONG));
        }
        return sizeof(LX_SOCKADDR_IN6);
    }
}

static
LONG64
LxInetCopyAddressOut(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Address,
    _In_ USHORT Port,
    _In_ BOOLEAN LoopbackV6,
    _In_opt_ const LX_SOCKADDR_IN6 *Address6,
    _In_ ULONG64 UserAddress,
    _In_ ULONG64 UserLength)
{
    UCHAR Buffer[sizeof(LX_SOCKADDR_IN6)];
    ULONG Length;
    LONG Available;
    LONG64 Result;

    if ((UserAddress == 0) || (UserLength == 0))
        return 0;
    if (LxInetStream6(Socket))
    {
        ASSERT(Address6 != NULL);
        Length = sizeof(*Address6);
        RtlCopyMemory(Buffer, Address6, Length);
    }
    else
        Length = LxInetFormatAddress(Socket, Address, Port, LoopbackV6, Buffer);
    Result = LxCopyFromUser(&Available, UserLength, sizeof(Available));
    if (Result != 0)
        return Result;
    if (Available < 0)
        return -LX_EINVAL;
    Result = LxCopyToUser(UserAddress, Buffer, min((ULONG)Available, Length));
    if (Result == 0)
        Result = LxCopyToUser(UserLength, &Length, sizeof(Length));
    return Result;
}

static
ULONG
LxInetMapEvents(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Events)
{
    ULONG Mask = 0;

    if (Events & (AFD_EVENT_RECEIVE | AFD_EVENT_ACCEPT))
        Mask |= LX_POLLIN | LX_POLLRDNORM;
    if (Events & AFD_EVENT_OOB_RECEIVE)
        Mask |= LX_POLLPRI;
    if (Events & (AFD_EVENT_SEND | AFD_EVENT_CONNECT))
        Mask |= LX_POLLOUT | LX_POLLWRNORM;
    if (Events & AFD_EVENT_DISCONNECT)
        Mask |= LX_POLLIN | LX_POLLRDNORM | LX_POLLRDHUP;
    if (Events & (AFD_EVENT_ABORT | AFD_EVENT_CLOSE))
        Mask |= LX_POLLIN | LX_POLLERR | LX_POLLHUP | LX_POLLRDHUP;
    if (Events & AFD_EVENT_CONNECT_FAIL)
        Mask |= LX_POLLOUT | LX_POLLERR | LX_POLLHUP;
    if ((Socket->Type == LX_SOCK_DGRAM) && !(Events & AFD_EVENT_SEND))
        Mask |= LX_POLLOUT | LX_POLLWRNORM;
    return Mask;
}

static
ULONG
LxInetQueryEvents(
    _In_ PLX_INET_SOCKET Socket,
    _Out_ PNTSTATUS ReadStatus)
{
    AFD_POLL_INFO Info;
    ULONG_PTR Information;

    *ReadStatus = STATUS_SUCCESS;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Timeout.QuadPart = 0;
    Info.HandleCount = 1;
    Info.Handles[0].Handle = (SOCKET)Socket->Handle;
    Info.Handles[0].Events = LX_INET_EVENTS;
    if (!NT_SUCCESS(LxAfdIoctl(Socket, IOCTL_AFD_SELECT, &Info, sizeof(Info), &Info, sizeof(Info), &Information)) || !Info.HandleCount)
        return 0;
    if (Info.Handles[0].Events & AFD_EVENT_RECEIVE)
        *ReadStatus = Info.Handles[0].Status;
    return Info.Handles[0].Events & LX_INET_EVENTS;
}

static
ULONG
LxInetCurrentEvents(
    _In_ PLX_INET_SOCKET Socket)
{
    NTSTATUS ReadStatus;

    return LxInetQueryEvents(Socket, &ReadStatus);
}

static VOID NTAPI LxInetSelectWork(_In_ PVOID Context);

static
PIRP
LxInetBuildIrp(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Code,
    _In_ PVOID Buffer,
    _In_ ULONG Length,
    _In_ PIO_COMPLETION_ROUTINE Routine,
    _In_opt_ PVOID Context)
{
    PIRP Irp = IoAllocateIrp(Socket->DeviceObject->StackSize, FALSE);
    PIO_STACK_LOCATION Stack;

    if (Irp == NULL)
        return NULL;
    Irp->RequestorMode = KernelMode;
    Irp->Tail.Overlay.OriginalFileObject = Socket->FileObject;
    if (METHOD_FROM_CTL_CODE(Code) == METHOD_BUFFERED)
    {
        Irp->AssociatedIrp.SystemBuffer = Buffer;
        Irp->UserBuffer = Buffer;
    }
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->FileObject = Socket->FileObject;
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = Length;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = (METHOD_FROM_CTL_CODE(Code) == METHOD_BUFFERED) ? Length : 0;
    Stack->Parameters.DeviceIoControl.Type3InputBuffer = Buffer;
    IoSetCompletionRoutine(Irp, Routine, Context, TRUE, TRUE, TRUE);
    return Irp;
}

static
VOID
LxInetFreeIrp(
    _In_ PIRP Irp)
{
    while (Irp->MdlAddress != NULL)
    {
        PMDL Mdl = Irp->MdlAddress;

        Irp->MdlAddress = Mdl->Next;
        if (Mdl->MdlFlags & MDL_PAGES_LOCKED)
            MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
    }
    IoFreeIrp(Irp);
}

static
VOID
LxInetQueueWork(
    _In_ PLX_INET_SOCKET Socket)
{
    PLX_INET_WORK Work = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Work), LX_TAG);

    if (Work == NULL)
        return;
    Work->Socket = Socket;
    ExInitializeWorkItem(&Work->Item, LxInetSelectWork, Work);
    ExQueueWorkItem(&Work->Item, DelayedWorkQueue);
}

static
VOID
LxInetWatch(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Mask,
    _In_ BOOLEAN Add)
{
    KIRQL OldIrql;
    ULONG Bit;

    KeAcquireSpinLock(&Socket->SelectLock, &OldIrql);
    for (Bit = 0; Bit < AFD_MAX_EVENT; Bit++)
    {
        if (Mask & (1UL << Bit))
        {
            if (Add)
                Socket->Watching[Bit]++;
            else
                Socket->Watching[Bit]--;
        }
    }
    KeReleaseSpinLock(&Socket->SelectLock, OldIrql);
}

static
NTSTATUS
NTAPI
LxInetSelectComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PLX_INET_SELECT Select = Context;
    PLX_INET_SOCKET Socket = Select->Socket;
    const BOOLEAN Answered = NT_SUCCESS(Irp->IoStatus.Status) && Select->Info.HandleCount;
    ULONG Events = Answered ? (Select->Info.Handles[0].Events & Select->Mask) : 0;

    UNREFERENCED_PARAMETER(DeviceObject);
    LxInetFreeIrp(Irp);
    LxInetWatch(Socket, Select->Mask, FALSE);
    ExFreePoolWithTag(Select, LX_TAG);
    if (Events != 0)
        LxPollWake(&Socket->Poll, LxInetMapEvents(Socket, Events));
    LxInetQueueWork(Socket);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
BOOLEAN
LxInetHasWaiters(
    _In_ PLX_INET_SOCKET Socket)
{
    KIRQL OldIrql;
    BOOLEAN Waiters;

    KeAcquireSpinLock(&Socket->Poll.Lock, &OldIrql);
    Waiters = !IsListEmpty(&Socket->Poll.Entries);
    KeReleaseSpinLock(&Socket->Poll.Lock, OldIrql);
    return Waiters;
}

static
VOID
LxInetArmWith(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Current,
    _In_ BOOLEAN Wake)
{
    PLX_INET_SELECT Select;
    ULONG Wanted, Bit;
    KIRQL OldIrql;
    PIRP Irp;

    if (Wake && (Current != 0))
        LxPollWake(&Socket->Poll, LxInetMapEvents(Socket, Current));

    Wanted = LX_INET_EVENTS & ~Current;
    KeAcquireSpinLock(&Socket->SelectLock, &OldIrql);
    for (Bit = 0; Bit < AFD_MAX_EVENT; Bit++)
    {
        if (Socket->Watching[Bit] != 0)
            Wanted &= ~(1UL << Bit);
    }
    KeReleaseSpinLock(&Socket->SelectLock, OldIrql);
    if ((Wanted == 0) || Socket->Closing)
        return;

    Select = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Select), LX_TAG);
    if (Select == NULL)
        return;
    if (!LxInetEndpointEnter(Socket))
    {
        ExFreePoolWithTag(Select, LX_TAG);
        return;
    }
    Select->Socket = Socket;
    Select->Mask = Wanted;
    Select->Info.Timeout.QuadPart = -36000000000LL;
    Select->Info.HandleCount = 1;
    Select->Info.Handles[0].Handle = (SOCKET)Socket->Handle;
    Select->Info.Handles[0].Events = Wanted;

    Irp = LxInetBuildIrp(Socket, IOCTL_AFD_SELECT, &Select->Info, sizeof(Select->Info), LxInetSelectComplete, Select);
    if (Irp == NULL)
    {
        LxInetEndpointLeave(Socket);
        ExFreePoolWithTag(Select, LX_TAG);
        return;
    }
    LxInetWatch(Socket, Wanted, TRUE);
    LxInetReference(Socket);
    IoCallDriver(Socket->DeviceObject, Irp);
    LxInetEndpointLeave(Socket);
}

static
VOID
LxInetArm(
    _In_ PLX_INET_SOCKET Socket)
{
    if (Socket->Closing || !LxInetHasWaiters(Socket))
        return;
    LxInetArmWith(Socket, LxInetCurrentEvents(Socket), TRUE);
}

static
VOID
NTAPI
LxInetSelectWork(
    _In_ PVOID Context)
{
    PLX_INET_WORK Work = Context;
    PLX_INET_SOCKET Socket = Work->Socket;

    ExFreePoolWithTag(Work, LX_TAG);
    LxInetArm(Socket);
    LxInetDereference(Socket);
}

static
BOOLEAN
LxInetNonBlocking(
    _In_ PLX_FILE File,
    _In_ ULONG Flags)
{
    return ((File->Flags & LX_O_NONBLOCK) != 0) || ((Flags & LX_MSG_DONTWAIT) != 0);
}

static
LONG64
LxInetWait(
    _In_ PLX_FILE File,
    _In_ ULONG Events,
    _In_ LONG64 Deadline)
{
    LARGE_INTEGER Timeout;

    if (Deadline == LX_SOCKET_NO_DEADLINE)
        return LxFileWait(File, Events, NULL);
    Timeout.QuadPart = (LONG64)KeQueryInterruptTime() - Deadline;
    if (Timeout.QuadPart >= 0)
        return -LX_EAGAIN;
    return LxFileWait(File, Events, &Timeout);
}

static
LONG64
LxInetTransfer(
    _In_ PLX_FILE File,
    _In_ PLX_INET_SOCKET Socket,
    _In_ BOOLEAN Send,
    _Inout_updates_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length,
    _In_ ULONG Flags,
    _In_ LONG64 Deadline,
    _Inout_opt_ PTA_IP_ADDRESS Address,
    _Out_opt_ PBOOLEAN Truncated)
{
    AFD_WSABUF Buf;
    ULONG_PTR Information = 0;
    NTSTATUS Status;
    LONG64 Result;

    if (Truncated != NULL)
        *Truncated = FALSE;
    for (;;)
    {
        Buf.len = Length;
        Buf.buf = (PCHAR)Buffer;

        if (Send && (Socket->Type == LX_SOCK_DGRAM))
        {
            AFD_SEND_INFO_UDP Info;

            RtlZeroMemory(&Info, sizeof(Info));
            Info.BufferArray = &Buf;
            Info.BufferCount = 1;
            Info.AfdFlags = AFD_IMMEDIATE;
            Info.TdiConnection.RemoteAddressLength = sizeof(*Address);
            Info.TdiConnection.RemoteAddress = Address;
            Status = LxAfdIoctl(Socket, IOCTL_AFD_SEND_DATAGRAM, &Info, sizeof(Info), NULL, 0, &Information);
        }
        else if (Send)
        {
            AFD_SEND_INFO Info;

            RtlZeroMemory(&Info, sizeof(Info));
            Info.BufferArray = &Buf;
            Info.BufferCount = 1;
            Info.AfdFlags = AFD_IMMEDIATE;
            Info.TdiFlags = (Flags & LX_MSG_OOB) ? TDI_SEND_EXPEDITED : 0;
            /* Urgent data sent to a socket of this host is at its receiver when the send returns: the request waits
               for the transport, which completes it behind what it looped back. Room is asked for first, so the
               wait is not for the peer to read. */
            if (Flags & LX_MSG_OOB)
                Info.AfdFlags = AFD_OVERLAPPED;
            if ((Flags & LX_MSG_OOB) && !(LxInetCurrentEvents(Socket) & AFD_EVENT_SEND))
                Status = STATUS_CANT_WAIT;
            else
                Status = LxAfdIoctl(Socket, IOCTL_AFD_SEND, &Info, sizeof(Info), NULL, 0, &Information);
        }
        else if (Socket->Type == LX_SOCK_DGRAM)
        {
            AFD_RECV_INFO_UDP Info;
            INT AddressLength = sizeof(*Address);

            RtlZeroMemory(&Info, sizeof(Info));
            Info.BufferArray = &Buf;
            Info.BufferCount = 1;
            Info.AfdFlags = AFD_IMMEDIATE;
            Info.TdiFlags = TDI_RECEIVE_NORMAL | ((Flags & LX_MSG_PEEK) ? TDI_RECEIVE_PEEK : 0);
            Info.Address = Address;
            Info.AddressLength = &AddressLength;
            if (!(Flags & LX_INET_GATE_HELD))
                KeWaitForSingleObject(&Socket->ReceiveGate, Executive, KernelMode, FALSE, NULL);
            if (!IsListEmpty(&Socket->Carried))
            {
                PLX_INET_CARRIED Item = CONTAINING_RECORD(Socket->Carried.Flink, LX_INET_CARRIED, Link);

                Information = min(Item->Length, Length);
                RtlCopyMemory(Buffer, Item->Data, Information);
                if (Address != NULL)
                    *Address = Item->Source;
                Status = (Item->Length > Length) ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
                if (!(Flags & LX_MSG_PEEK))
                {
                    ASSERT(Socket->CarriedBytes >= Item->Length);
                    Socket->CarriedBytes -= Item->Length;
                    RemoveEntryList(&Item->Link);
                    LxFreePaged(Item);
                }
            }
            else
            {
                Status = LxAfdIoctl(Socket, IOCTL_AFD_RECV_DATAGRAM, &Info, sizeof(Info), NULL, 0, &Information);
            }
            if (!(Flags & LX_INET_GATE_HELD))
                KeSetEvent(&Socket->ReceiveGate, IO_NO_INCREMENT, FALSE);
            if ((Status == STATUS_BUFFER_OVERFLOW) && (Truncated != NULL))
            {
                *Truncated = TRUE;
                Status = STATUS_SUCCESS;
            }
        }
        else
        {
            AFD_RECV_INFO Info;

            RtlZeroMemory(&Info, sizeof(Info));
            Info.BufferArray = &Buf;
            Info.BufferCount = 1;
            Info.AfdFlags = AFD_IMMEDIATE;
            Info.TdiFlags = ((Flags & LX_MSG_OOB) ? TDI_RECEIVE_EXPEDITED : TDI_RECEIVE_NORMAL) |
                            ((Flags & LX_MSG_PEEK) ? TDI_RECEIVE_PEEK : 0);
            Status = LxAfdIoctl(Socket, IOCTL_AFD_RECV, &Info, sizeof(Info), NULL, 0, &Information);
            if ((Status == STATUS_GRACEFUL_DISCONNECT) || (Status == STATUS_END_OF_FILE))
            {
                Status = STATUS_SUCCESS;
                Information = 0;
            }
        }

        if (NT_SUCCESS(Status))
        {
            LxInetArm(Socket);
            return (LONG64)Information;
        }
        if ((Status != STATUS_CANT_WAIT) || LxInetNonBlocking(File, Flags))
            break;

        Result = LxInetWait(File, Send ? LX_POLLOUT : LX_POLLIN, Deadline);
        if (Result != 0)
            return Result;
    }

    LxInetArm(Socket);
    return -LxInetErrno(Status);
}

LONG64
LxInetSocket(
    _In_ PLX_PROCESS Process,
    _In_ ULONG Family,
    _In_ ULONG Type,
    _In_ ULONG Protocol,
    _In_ ULONG Flags)
{
    PLX_INET_SOCKET Socket;
    PLX_FILE File;
    LONG Error;
    LONG Fd;

    if ((Type != LX_SOCK_STREAM) && (Type != LX_SOCK_DGRAM))
        return (Type == LX_SOCK_RAW) ? -LX_EPROTONOSUPPORT : -LX_ESOCKTNOSUPPORT;
    if ((Type == LX_SOCK_STREAM) && (Protocol != 0) && (Protocol != LX_IPPROTO_TCP) && (Protocol != LX_IPPROTO_MPTCP))
        return -LX_EPROTONOSUPPORT;
    if ((Type == LX_SOCK_DGRAM) && (Protocol != 0) && (Protocol != LX_IPPROTO_UDP))
        return -LX_EPROTONOSUPPORT;

    Socket = LxInetCreate(Family, Type, (Protocol != 0) ? Protocol :
                          ((Type == LX_SOCK_STREAM) ? LX_IPPROTO_TCP : LX_IPPROTO_UDP), &Error);
    if (Socket == NULL)
        return Error;
    File = LxInetFileCreate(Socket, Flags);
    if (File == NULL)
    {
        Socket->Closing = TRUE;
        ZwClose(Socket->Handle);
        LxInetDereference(Socket);
        return -LX_ENOMEM;
    }
    if (Socket->Protocol == LX_IPPROTO_MPTCP)
    {
        Socket->MptcpNetNs = LxProcessNs(Process, LxNsNet);
        ASSERT(Socket->MptcpNetNs != NULL);
        LxNsReference(Socket->MptcpNetNs);
        Socket->MptcpPolicy = Socket->MptcpNetNs->Net.MptcpPolicy;
        Socket->MptcpUserspace = !!ReadAcquire(&Socket->MptcpNetNs->Net.Sysctl[LxNetPmType]);
        MpPolicyReference(Socket->MptcpPolicy);
    }
    Fd = LxFdInstall(Process, File, 0, (Flags & LX_SOCK_CLOEXEC) != 0);
    LxFileDereference(File);
    return Fd;
}

BOOLEAN
LxInetIsFile(
    _In_ PLX_FILE File)
{
    return File->Ops == &LxInetOps;
}

static
BOOLEAN
LxInetClaimPort(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Address,
    _In_ USHORT Port)
{
    BOOLEAN Free = TRUE;
    PLIST_ENTRY Entry;

    if ((Socket->Type != LX_SOCK_DGRAM) || (Port == 0))
        return TRUE;

    ExAcquireFastMutex(&LxInetBoundLock);
    ASSERT(IsListEmpty(&Socket->BoundLink));
    for (Entry = LxInetBound.Flink; Free && (Entry != &LxInetBound); Entry = Entry->Flink)
    {
        PLX_INET_SOCKET Other = CONTAINING_RECORD(Entry, LX_INET_SOCKET, BoundLink);

        Free = (Other->BoundPort != Port) || (Other->Protocol != Socket->Protocol) ||
               ((Other->BoundAddress != Address) && (Other->BoundAddress != 0) && (Address != 0)) ||
               (Other->ReuseAddress && Socket->ReuseAddress);
    }
    if (Free)
    {
        Socket->BoundPort = Port;
        Socket->BoundAddress = Address;
        InsertTailList(&LxInetBound, &Socket->BoundLink);
    }
    ExReleaseFastMutex(&LxInetBoundLock);
    return Free;
}

static
VOID
LxInetRecordPort(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Address,
    _In_ USHORT Port)
{
    if (Port == 0)
        return;
    ExAcquireFastMutex(&LxInetBoundLock);
    if (IsListEmpty(&Socket->BoundLink))
    {
        Socket->BoundPort = Port;
        Socket->BoundAddress = Address;
        InsertTailList(&LxInetBound, &Socket->BoundLink);
    }
    ExReleaseFastMutex(&LxInetBoundLock);
}

static
VOID
LxInetReleasePort(
    _In_ PLX_INET_SOCKET Socket)
{
    ExAcquireFastMutex(&LxInetBoundLock);
    if (!IsListEmpty(&Socket->BoundLink))
    {
        RemoveEntryList(&Socket->BoundLink);
        InitializeListHead(&Socket->BoundLink);
    }
    ExReleaseFastMutex(&LxInetBoundLock);
}

static
BOOLEAN
LxInetMapped(
    _In_ const LX_SOCKADDR_IN6 *Address)
{
    static const UCHAR Prefix[12] = { 0,0,0,0, 0,0,0,0, 0,0,0xFF,0xFF };

    return RtlEqualMemory(Address->Address, Prefix, sizeof(Prefix));
}

static
LONG
LxInetBindAddress(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Address,
    _In_ USHORT Port,
    _In_opt_ const LX_SOCKADDR_IN6 *Address6)
{
    static const UCHAR Any[16] = {0};
    UCHAR Buffer[FIELD_OFFSET(AFD_BIND_DATA, Address) + sizeof(TA_IP6_ADDRESS) + FIELD_OFFSET(TA_ADDRESS, Address) + TDI_ADDRESS_LENGTH_IP];
    PAFD_BIND_DATA Bind = (PAFD_BIND_DATA)Buffer;
    ULONG Previous = Socket->BoundAddress;
    NTSTATUS Status;

    if (!LxInetClaimPort(Socket, Address, Port))
        return -LX_EADDRINUSE;
    RtlZeroMemory(Buffer, sizeof(Buffer));
    Bind->ShareType = Socket->ReuseAddress ? AFD_SHARE_REUSE : AFD_SHARE_UNIQUE;
    LxInetSetStreamAddress(Socket, &Bind->Address, Address, Port, Address6);
    if (LxInetStream6(Socket))
    {
        BOOLEAN Mapped = Address6 && LxInetMapped(Address6);

        if (Socket->V6Only && Mapped)
            return -LX_EINVAL;
        if (!Socket->V6Only && (Mapped || !Address6 || RtlEqualMemory(Address6->Address, Any, sizeof(Any))))
        {
            PTA_ADDRESS Extra = (PTA_ADDRESS)(Bind->Address.Address[0].Address + Bind->Address.Address[0].AddressLength);

            Bind->Address.TAAddressCount = 2;
            Extra->AddressType = TDI_ADDRESS_TYPE_IP;
            Extra->AddressLength = TDI_ADDRESS_LENGTH_IP;
            RtlCopyMemory(Extra->Address, &Port, sizeof(Port));
        }
    }
    Status = LxAfdIoctl(Socket, IOCTL_AFD_BIND, Buffer, sizeof(Buffer), Buffer, sizeof(Buffer), NULL);
    if (!NT_SUCCESS(Status))
    {
        LxInetReleasePort(Socket);
        Socket->BoundAddress = Previous;
        /* A sharing socket refused by an exclusive owner of the address is a busy address to Linux */
        if ((Status == STATUS_ACCESS_DENIED) && Socket->ReuseAddress)
            return -LX_EADDRINUSE;
        return -LxInetErrno(Status);
    }
    Socket->State = LX_INET_BOUND;
    Socket->BoundAddress = Address;
    Socket->BoundIndex = (Address != 0) ? LxNetlinkAddressIndex(Address) : 0;
    if ((Socket->Type == LX_SOCK_DGRAM) && (Port == 0))
    {
        UCHAR Name[FIELD_OFFSET(TDI_ADDRESS_INFO, Address) + sizeof(TA_IP_ADDRESS)];
        PTA_IP_ADDRESS Local = (PTA_IP_ADDRESS)&((PTDI_ADDRESS_INFO)Name)->Address;

        RtlZeroMemory(Name, sizeof(Name));
        if (NT_SUCCESS(LxAfdIoctl(Socket, IOCTL_AFD_GET_SOCK_NAME, NULL, 0, Name, sizeof(Name), NULL)))
            LxInetRecordPort(Socket, Address, Local->Address[0].Address[0].sin_port);
    }
    return 0;
}

LONG64
LxInetBind(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File)
{
    PLX_INET_SOCKET Socket = File->Object;
    ULONG Address;
    USHORT Port;
    BOOLEAN LoopbackV6;
    LX_SOCKADDR_IN6 Address6 = {0};
    LONG Error;

    Error = LxInetParseAddress(Socket, Call->Args[1], (ULONG)Call->Args[2], FALSE, &Address, &Port, &LoopbackV6, &Address6);
    if (Error != 0)
        return Error;
    LxInetLock(Socket);
    Error = (Socket->State != LX_INET_CREATED) ? -LX_EINVAL : LxInetBindAddress(Socket, Address, Port, &Address6);
    if ((Error == 0) && (Port != 0))
        Socket->PortLocked = TRUE;
    LxInetUnlock(Socket);
    return Error;
}

/* Moves the datagrams a read would still deliver off the endpoint, so that they outlive it */
static
VOID
LxInetCarryQueued(
    _In_ PLX_FILE File,
    _In_ PLX_INET_SOCKET Socket)
{
    PUCHAR Bounce = LxAllocPaged(65536);
    TA_IP_ADDRESS Source;
    PLX_INET_CARRIED Item;
    BOOLEAN Truncated;
    LIST_ENTRY Taken;
    LONG64 Received;

    if (Bounce == NULL)
        return;
    InitializeListHead(&Taken);
    KeWaitForSingleObject(&Socket->ReceiveGate, Executive, KernelMode, FALSE, NULL);
    for (;;)
    {
        RtlZeroMemory(&Source, sizeof(Source));
        Received = LxInetTransfer(File, Socket, FALSE, Bounce, 65536, LX_MSG_DONTWAIT | LX_INET_GATE_HELD,
                                  LX_SOCKET_NO_DEADLINE, &Source, &Truncated);
        if (Received == -LX_ECONNREFUSED)
            continue;
        if (Received < 0)
            break;
        if (Socket->QueuedAtConnect != 0)
        {
            Socket->QueuedAtConnect -= min(Socket->QueuedAtConnect, (ULONG)Received);
        }
        else if (Socket->PeerValid && ((((PLX_SOCKADDR_IN)&Source)->Address != Socket->PeerAddress) ||
                                       (((PLX_SOCKADDR_IN)&Source)->Port != Socket->PeerPort)))
        {
            continue;
        }
        Item = LxAllocPaged(FIELD_OFFSET(LX_INET_CARRIED, Data) + (SIZE_T)Received);
        if (Item == NULL)
            break;
        Item->Source = Source;
        Item->Length = (ULONG)Received;
        RtlCopyMemory(Item->Data, Bounce, (SIZE_T)Received);
        InsertTailList(&Taken, &Item->Link);
    }
    ASSERT(IsListEmpty(&Socket->Carried));
    while (!IsListEmpty(&Taken))
    {
        Item = CONTAINING_RECORD(RemoveHeadList(&Taken), LX_INET_CARRIED, Link);
        InsertTailList(&Socket->Carried, &Item->Link);
        Socket->CarriedBytes += Item->Length;
    }
    KeSetEvent(&Socket->ReceiveGate, IO_NO_INCREMENT, FALSE);
    LxFreePaged(Bounce);
}

/* Returns a datagram socket whose port nobody asked for to the unbound state, on a fresh endpoint */
static
LONG
LxInetReleaseBinding(
    _In_ PLX_FILE File,
    _In_ PLX_INET_SOCKET Socket)
{
    PFILE_OBJECT FileObject, OldFileObject;
    HANDLE Handle, OldHandle;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(Socket->Type == LX_SOCK_DGRAM);
    ASSERT(Socket->State == LX_INET_BOUND);
    ASSERT(!Socket->PortLocked);
    ASSERT(!Socket->Closing);

    Status = LxAfdOpenEndpoint(Socket, &Handle, &FileObject);
    if (!NT_SUCCESS(Status))
        return -LxInetErrno(Status);
    LxInetCarryQueued(File, Socket);

    ExWaitForRundownProtectionRelease(&Socket->EndpointRundown);
    KeAcquireSpinLock(&Socket->SelectLock, &OldIrql);
    OldHandle = Socket->Handle;
    OldFileObject = Socket->FileObject;
    Socket->Handle = Handle;
    Socket->FileObject = FileObject;
    Socket->DeviceObject = IoGetRelatedDeviceObject(FileObject);
    KeReleaseSpinLock(&Socket->SelectLock, OldIrql);
    ExReInitializeRundownProtection(&Socket->EndpointRundown);

    ZwClose(OldHandle);
    ObDereferenceObject(OldFileObject);
    LxInetReleasePort(Socket);
    Socket->State = LX_INET_CREATED;
    Socket->QueuedAtConnect = 0;
    LxInetArm(Socket);
    return 0;
}

static
LONG
LxInetPrepareStream(
    _In_ PLX_INET_SOCKET Socket)
{
    AFD_TDI_HANDLE_DATA Handles = {0};
    MP_POLICY_BINDING Binding;
    ULONG Flags = AFD_ADDRESS_HANDLE;
    NTSTATUS Status;
    LONG Error;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Socket->Type == LX_SOCK_STREAM);
    if (Socket->State == LX_INET_CREATED)
    {
        Error = LxInetBindAddress(Socket, 0, 0, NULL);
        if (Error)
            return Error;
    }
    if (Socket->Protocol != LX_IPPROTO_MPTCP)
        return 0;
    ASSERT(Socket->MptcpPolicy != NULL);
    Status = LxAfdIoctl(Socket, IOCTL_AFD_GET_TDI_HANDLES, &Flags, sizeof(Flags), &Handles, sizeof(Handles), NULL);
    if (!NT_SUCCESS(Status))
        return -LxInetErrno(Status);
    if (!Handles.TdiAddressHandle)
        return -LX_EINVAL;
    Binding.Policy = Socket->MptcpPolicy;
    Binding.Userspace = Socket->MptcpUserspace;
    Binding.JoinOnly = Socket->JoinOnly;
    Status = LxAfdIoctlHandle(Handles.TdiAddressHandle, IOCTL_LIBERNT_MPTCP_LIMITS, &Binding, sizeof(Binding), NULL, 0, NULL);
    ZwClose(Handles.TdiAddressHandle);
    return NT_SUCCESS(Status) ? 0 : -LxInetErrno(Status);
}

static
BOOLEAN
LxInetListenerAddress(PLX_INET_SOCKET Socket, MP_EVENT *Event)
{
    UCHAR Buffer[FIELD_OFFSET(TDI_ADDRESS_INFO, Address) + sizeof(TA_IP6_ADDRESS)] = {0};
    PTA_IP_ADDRESS Address = (PTA_IP_ADDRESS)&((PTDI_ADDRESS_INFO)Buffer)->Address;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Socket->MptcpPolicy || !NT_SUCCESS(LxAfdIoctl(Socket, IOCTL_AFD_GET_SOCK_NAME, NULL, 0, Buffer, sizeof(Buffer), NULL)))
        return FALSE;
    if (LxInetStream6(Socket))
    {
        LX_SOCKADDR_IN6 Local;

        LxInetReadAddress6((PTA_IP6_ADDRESS)Address, &Local);
        Event->Ipv6 = TRUE;
        RtlCopyMemory(Event->Local, Local.Address, sizeof(Local.Address));
        Event->LocalPort = Local.Port;
    }
    else
    {
        RtlCopyMemory(Event->Local, &Address->Address[0].Address[0].in_addr, sizeof(ULONG));
        Event->LocalPort = Address->Address[0].Address[0].sin_port;
    }
    return TRUE;
}

static
LONG
LxInetStartListen(PLX_INET_SOCKET Socket, LONG Backlog)
{
    AFD_LISTEN_DATA Listen;
    NTSTATUS Status;
    LONG Error = 0;

    if (Socket->Type != LX_SOCK_STREAM)
        return -LX_EOPNOTSUPP;

    LxInetLock(Socket);
    if (Socket->State == LX_INET_LISTENING)
    {
        LxInetUnlock(Socket);
        return 0;
    }
    if ((Socket->State == LX_INET_CONNECTED) || (Socket->State == LX_INET_CONNECTING))
    {
        LxInetUnlock(Socket);
        return -LX_EINVAL;
    }
    Error = LxInetPrepareStream(Socket);
    if (Error == 0)
    {
        RtlZeroMemory(&Listen, sizeof(Listen));
        Listen.Backlog = (Backlog <= 0) ? 1 : (ULONG)min(Backlog, 4096);
        Status = LxAfdIoctl(Socket, IOCTL_AFD_START_LISTEN, &Listen, sizeof(Listen), NULL, 0, NULL);
        if (NT_SUCCESS(Status))
        {
            MP_EVENT Event = {0};

            Socket->State = LX_INET_LISTENING;
            /* The path manager publishes join-only listeners at endpoint commit. */
            if (!Socket->JoinOnly && LxInetListenerAddress(Socket, &Event))
            {
                Event.Kind = MpEventListenerCreated;
                MpPublish(Socket->MptcpPolicy, &Event);
            }
        }
        else
            Error = -LxInetErrno(Status);
    }
    LxInetUnlock(Socket);
    if (!Socket->JoinOnly)
        LxInetArm(Socket);
    return Error;
}

LONG64
LxInetListen(_In_ PLX_CALL Call, _In_ PLX_FILE File)
{
    return LxInetStartListen(File->Object, (LONG)Call->Args[1]);
}

LONG
LxInetEndpointListener(MP_POLICY *Policy, const MP_ENDPOINT *Endpoint, PLX_FILE *Result)
{
    PLX_INET_SOCKET Socket;
    PLX_FILE File;
    ULONG Address = 0;
    USHORT Port = RtlUshortByteSwap(Endpoint->Port);
    LX_SOCKADDR_IN6 Address6 = {0};
    LONG Error;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Policy != NULL);
    ASSERT(Port != 0);
    ASSERT(Endpoint->Flags & MP_ENDPOINT_SIGNAL);
    *Result = NULL;
    Socket = LxInetCreate(Endpoint->Ipv6 ? LX_AF_INET6 : LX_AF_INET, LX_SOCK_STREAM, LX_IPPROTO_MPTCP, &Error);
    if (!Socket)
        return Error;
    File = LxInetFileCreate(Socket, 0);
    if (!File)
    {
        Socket->Closing = TRUE;
        ZwClose(Socket->Handle);
        LxInetDereference(Socket);
        return -LX_ENOMEM;
    }
    MpPolicyReference(Policy);
    Socket->MptcpPolicy = Policy;
    Socket->JoinOnly = TRUE;
    if (Endpoint->Ipv6)
    {
        Address6.Family = LX_AF_INET6;
        Address6.Port = Port;
        RtlCopyMemory(Address6.Address, Endpoint->Address, sizeof(Address6.Address));
    }
    else
        RtlCopyMemory(&Address, Endpoint->Address, sizeof(Address));
    Error = LxInetBindAddress(Socket, Address, Port, Endpoint->Ipv6 ? &Address6 : NULL);
    if (!Error)
        Error = LxInetStartListen(Socket, 1);
    if (Error)
        LxFileDereference(File);
    else
        *Result = File;
    return Error;
}

static
NTSTATUS
NTAPI
LxInetConnectComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PLX_INET_SOCKET Socket = Context;
    NTSTATUS Status = Irp->IoStatus.Status;

    UNREFERENCED_PARAMETER(DeviceObject);
    LxInetFreeIrp(Irp);
    if (NT_SUCCESS(Status))
    {
        Socket->State = LX_INET_CONNECTED;
        LxPollWake(&Socket->Poll, LX_POLLOUT | LX_POLLWRNORM);
    }
    else
    {
        InterlockedExchange(&Socket->Error,
                            ((Status == STATUS_REMOTE_DISCONNECT) || (Status == STATUS_CONNECTION_RESET)) ?
                            LX_ECONNREFUSED : LxInetErrno(Status));
        Socket->State = LX_INET_BOUND;
        LxPollWake(&Socket->Poll, LX_POLLOUT | LX_POLLERR | LX_POLLHUP);
    }
    LxInetQueueWork(Socket);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* Nothing but this host is reachable from a loopback source address */
static
BOOLEAN
LxInetOffHost(
    _In_ ULONG Source,
    _In_ ULONG Destination)
{
    /* TODO: broadcast and multicast destinations are let through unchecked */
    return ((Source & 0xFF) == 127) && ((Destination & 0xFF) != 127) && ((Destination & 0xF0) != 0xE0) &&
           (Destination != 0xFFFFFFFF) && (LxNetlinkAddressIndex(Destination) == 0);
}

LONG64
LxInetConnect(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File)
{
    PLX_INET_SOCKET Socket = File->Object;
    PAFD_CONNECT_INFO Connect = (PAFD_CONNECT_INFO)Socket->ConnectBuffer;
    ULONG Address, Source;
    USHORT Port, Family = 0;
    BOOLEAN LoopbackV6;
    LX_SOCKADDR_IN6 Address6 = {0};
    LONG64 Result, Deadline;
    KIRQL OldIrql;
    LONG Error;
    PIRP Irp;

    if ((ULONG)Call->Args[2] >= sizeof(USHORT))
        LxCopyFromUser(&Family, Call->Args[1], sizeof(Family));
    if ((Family == LX_AF_UNSPEC) && (Socket->Type == LX_SOCK_DGRAM))
    {
        LxInetLock(Socket);
        Error = ((Socket->State == LX_INET_BOUND) && !Socket->PortLocked) ? LxInetReleaseBinding(File, Socket) : 0;
        if (Error == 0)
        {
            Socket->PeerValid = FALSE;
            Socket->SourceAddress = 0;
        }
        LxInetUnlock(Socket);
        return Error;
    }

    Error = LxInetParseAddress(Socket, Call->Args[1], (ULONG)Call->Args[2], TRUE, &Address, &Port, &LoopbackV6, &Address6);
    if (Error != 0)
        return Error;

    LxInetLock(Socket);
    if (Socket->Type == LX_SOCK_DGRAM)
    {
        PLX_INET_OPTION Broadcast = LxInetFindOption(Socket, LX_SOL_SOCKET, LX_SO_BROADCAST);

        /* The wildcard address as a destination means this host */
        if (Address == 0)
            Address = 0x0100007F;
        if ((Address == 0xFFFFFFFF) && ((Broadcast == NULL) || (Broadcast->Value == 0)))
        {
            LxInetUnlock(Socket);
            return -LX_EACCES;
        }
        Source = (Socket->BoundAddress != 0) ? Socket->BoundAddress : Socket->SourceAddress;
        if (LxInetOffHost(Source, Address))
        {
            LxInetUnlock(Socket);
            return -LX_EINVAL;
        }
        if (Socket->State == LX_INET_CREATED)
            Error = LxInetBindAddress(Socket, Socket->BoundAddress, 0, NULL);
        if (Error == 0)
        {
            AFD_INFO Info;

            if (Source == 0)
                Socket->SourceAddress = LxNetlinkSourceAddress(Address);

            /* Datagrams that were already queued stay readable whoever sent them; only later ones are held to the peer */
            RtlZeroMemory(&Info, sizeof(Info));
            Info.InformationClass = AFD_INFO_RECEIVE_CONTENT_SIZE;
            Socket->QueuedAtConnect = 0;
            if (NT_SUCCESS(LxAfdIoctl(Socket, IOCTL_AFD_GET_INFO, &Info, sizeof(Info), &Info, sizeof(Info), NULL)))
                Socket->QueuedAtConnect = Info.Information.Ulong;
            Socket->QueuedAtConnect += Socket->CarriedBytes;
            Socket->PeerAddress = Address;
            Socket->PeerPort = Port;
            Socket->PeerLoopbackV6 = LoopbackV6;
            Socket->PeerValid = TRUE;
        }
        LxInetUnlock(Socket);
        return Error;
    }

    if (Socket->State == LX_INET_CONNECTED)
    {
        LxInetUnlock(Socket);
        return -LX_EISCONN;
    }
    if (Socket->State == LX_INET_CONNECTING)
    {
        LxInetUnlock(Socket);
        return -LX_EALREADY;
    }
    if (Socket->State == LX_INET_LISTENING)
    {
        LxInetUnlock(Socket);
        return -LX_EINVAL;
    }

    if (LxInetStream6(Socket) && Socket->V6Only && LxInetMapped(&Address6))
    {
        LxInetUnlock(Socket);
        return -LX_ENETUNREACH;
    }
    if (Socket->Protocol == LX_IPPROTO_MPTCP || (LxInetStream6(Socket) && LxInetMapped(&Address6)))
    {
        Error = LxInetPrepareStream(Socket);
        if (Error)
        {
            LxInetUnlock(Socket);
            return Error;
        }
    }
    RtlZeroMemory(Socket->ConnectBuffer, sizeof(Socket->ConnectBuffer));
    LxInetSetStreamAddress(Socket, &Connect->RemoteAddress, Address, Port, &Address6);
    if (LxInetStream6(Socket))
        Socket->Peer6 = Address6;
    Socket->PeerAddress = Address;
    Socket->PeerPort = Port;
    Socket->PeerLoopbackV6 = LoopbackV6;
    InterlockedExchange(&Socket->Error, 0);

    Irp = LxInetBuildIrp(Socket, IOCTL_AFD_CONNECT, Socket->ConnectBuffer, sizeof(Socket->ConnectBuffer),
                         LxInetConnectComplete, Socket);
    if (Irp == NULL)
    {
        LxInetUnlock(Socket);
        return -LX_ENOMEM;
    }
    KeAcquireSpinLock(&Socket->SelectLock, &OldIrql);
    Socket->State = LX_INET_CONNECTING;
    KeReleaseSpinLock(&Socket->SelectLock, OldIrql);
    LxInetReference(Socket);
    LxInetReference(Socket);
    LxInetUnlock(Socket);
    IoCallDriver(Socket->DeviceObject, Irp);

    Deadline = LxSocketDeadline(Socket->SendTimeout);
    while (Socket->State == LX_INET_CONNECTING)
    {
        if (File->Flags & LX_O_NONBLOCK)
        {
            LxInetDereference(Socket);
            return -LX_EINPROGRESS;
        }
        Result = LxInetWait(File, LX_POLLOUT, Deadline);
        if (Result != 0)
        {
            LxInetDereference(Socket);
            return (Result == -LX_EAGAIN) ? -LX_EINPROGRESS : Result;
        }
    }

    Error = (Socket->State == LX_INET_CONNECTED) ? 0 : -InterlockedExchange(&Socket->Error, 0);
    LxInetDereference(Socket);
    return Error;
}

static
LONG
LxInetMptcpSnapshot(
    _In_ PLX_INET_SOCKET Socket,
    _Out_ MP_SOCKET_INFO *Info)
{
    AFD_TDI_HANDLE_DATA Handles = {0};
    ULONG Flags = AFD_CONNECTION_HANDLE;
    ULONG_PTR Bytes;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Socket->Protocol == LX_IPPROTO_MPTCP);
    Status = LxAfdIoctl(Socket, IOCTL_AFD_GET_TDI_HANDLES, &Flags, sizeof(Flags), &Handles, sizeof(Handles), NULL);
    if (!NT_SUCCESS(Status))
        return -LxInetErrno(Status);
    if (!Handles.TdiConnectionHandle)
        return -LX_ENOTCONN;
    Status = LxAfdIoctlHandle(Handles.TdiConnectionHandle, IOCTL_LIBERNT_MPTCP_QUERY, NULL, 0, Info, sizeof(*Info), &Bytes);
    ZwClose(Handles.TdiConnectionHandle);
    if (!NT_SUCCESS(Status))
        return -LxInetErrno(Status);
    if (Bytes != sizeof(*Info) || Info->Count > RTL_NUMBER_OF(Info->Paths))
        return -LX_EIO;
    return 0;
}

LONG64
LxInetAccept(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File,
    _In_ ULONG Flags)
{
    PLX_INET_SOCKET Socket = File->Object, Child;
    UCHAR Received[FIELD_OFFSET(AFD_RECEIVED_ACCEPT_DATA, Address) + sizeof(TA_IP6_ADDRESS)];
    PAFD_RECEIVED_ACCEPT_DATA Pending = (PAFD_RECEIVED_ACCEPT_DATA)Received;
    PTA_IP_ADDRESS Remote = (PTA_IP_ADDRESS)&Pending->Address;
    AFD_ACCEPT_DATA Accept;
    LONG64 Result, Deadline;
    PLX_FILE ChildFile;
    NTSTATUS Status;
    LONG Error;
    LONG Fd;

    if (Flags & ~(LX_SOCK_NONBLOCK | LX_SOCK_CLOEXEC))
        return -LX_EINVAL;
    if (Socket->Type != LX_SOCK_STREAM)
        return -LX_EOPNOTSUPP;
    if (Socket->State != LX_INET_LISTENING)
        return -LX_EINVAL;

    Deadline = LxSocketDeadline(Socket->RecvTimeout);
    for (;;)
    {
        RtlZeroMemory(Received, sizeof(Received));
        Status = LxAfdIoctl(Socket, IOCTL_AFD_WAIT_FOR_LISTEN, NULL, 0, Received, sizeof(Received), NULL);
        if (Status == STATUS_CANT_WAIT && !(File->Flags & LX_O_NONBLOCK))
        {
            Result = LxInetWait(File, LX_POLLIN, Deadline);
            if (Result != 0)
                return Result;
            continue;
        }
        if (!NT_SUCCESS(Status))
        {
            LxInetArm(Socket);
            return -LxInetErrno(Status);
        }

        Child = LxInetCreate(Socket->Family, Socket->Type, Socket->Protocol, &Error);
        if (Child == NULL)
        {
            LxInetArm(Socket);
            return Error;
        }

        RtlZeroMemory(&Accept, sizeof(Accept));
        Accept.SequenceNumber = Pending->SequenceNumber;
        Accept.ListenHandle = Child->Handle;
        Status = LxAfdIoctl(Socket, IOCTL_AFD_ACCEPT, &Accept, sizeof(Accept), NULL, 0, NULL);
        LxInetArm(Socket);
        if (NT_SUCCESS(Status))
            break;
        Child->Closing = TRUE;
        ZwClose(Child->Handle);
        LxInetDereference(Child);
        if (Status != STATUS_UNSUCCESSFUL)
            return -LxInetErrno(Status);
    }

    Child->State = LX_INET_CONNECTED;
    if (Child->Protocol == LX_IPPROTO_MPTCP)
    {
        MP_SOCKET_INFO Snapshot = {0};

        Error = LxInetMptcpSnapshot(Child, &Snapshot);
        if (Error)
        {
            Child->Closing = TRUE;
            ZwClose(Child->Handle);
            LxInetDereference(Child);
            return Error;
        }
        if (!Snapshot.Established)
            Child->Protocol = LX_IPPROTO_TCP;
    }
    if (LxInetStream6(Child))
        LxInetReadAddress6((PTA_IP6_ADDRESS)Remote, &Child->Peer6);
    else
    {
        Child->PeerAddress = Remote->Address[0].Address[0].in_addr;
        Child->PeerPort = Remote->Address[0].Address[0].sin_port;
    }
    Child->ReuseAddress = Socket->ReuseAddress;
    Child->V6Only = Socket->V6Only;
    if (Child->Protocol == LX_IPPROTO_MPTCP)
    {
        Child->MptcpPolicy = Socket->MptcpPolicy;
        Child->MptcpUserspace = Socket->MptcpUserspace;
        MpPolicyReference(Child->MptcpPolicy);
    }

    ChildFile = LxInetFileCreate(Child, Flags);
    if (ChildFile == NULL)
    {
        Child->Closing = TRUE;
        ZwClose(Child->Handle);
        LxInetDereference(Child);
        return -LX_ENOMEM;
    }
    if (Child->MptcpPolicy)
    {
        Child->MptcpNetNs = Socket->MptcpNetNs;
        ASSERT(Child->MptcpNetNs != NULL);
        LxNsReference(Child->MptcpNetNs);
    }
    Result = LxInetCopyAddressOut(Child, Child->PeerAddress, Child->PeerPort, Child->PeerLoopbackV6, &Child->Peer6, Call->Args[1], Call->Args[2]);
    Fd = Result == 0 ? LxFdInstall(Call->Process, ChildFile, 0, (Flags & LX_SOCK_CLOEXEC) != 0) : (LONG)Result;
    LxFileDereference(ChildFile);
    return Fd;
}

LONG64
LxInetName(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File,
    _In_ BOOLEAN Peer)
{
    PLX_INET_SOCKET Socket = File->Object;
    UCHAR Buffer[FIELD_OFFSET(TDI_ADDRESS_INFO, Address) + sizeof(TA_IP6_ADDRESS)];
    PTA_IP_ADDRESS Address = (PTA_IP_ADDRESS)&((PTDI_ADDRESS_INFO)Buffer)->Address;
    NTSTATUS Status;

    if (Peer)
    {
        if ((Socket->Type == LX_SOCK_DGRAM) ? (!Socket->PeerValid || (Socket->PeerPort == 0)) :
                                              (Socket->State != LX_INET_CONNECTED))
        {
            return -LX_ENOTCONN;
        }
        return LxInetCopyAddressOut(Socket, Socket->PeerAddress, Socket->PeerPort, Socket->PeerLoopbackV6, &Socket->Peer6,
                                    Call->Args[1], Call->Args[2]);
    }

    RtlZeroMemory(Buffer, sizeof(Buffer));
    if (Socket->State != LX_INET_CREATED)
    {
        Status = LxAfdIoctl(Socket, IOCTL_AFD_GET_SOCK_NAME, NULL, 0, Buffer, sizeof(Buffer), NULL);
        if (!NT_SUCCESS(Status))
            RtlZeroMemory(Buffer, sizeof(Buffer));
    }
    else if (Socket->Type == LX_SOCK_DGRAM)
    {
        /* The address a bind named outlives the port a disconnect released */
        Address->Address[0].Address[0].in_addr = Socket->BoundAddress;
    }
    /* A connected datagram socket left on the wildcard address reports the address its datagrams to the peer leave from */
    if ((Socket->Type == LX_SOCK_DGRAM) && Socket->PeerValid && (Address->Address[0].Address[0].in_addr == 0))
        Address->Address[0].Address[0].in_addr = Socket->SourceAddress;
    if (LxInetStream6(Socket))
    {
        LX_SOCKADDR_IN6 Local;

        LxInetReadAddress6((PTA_IP6_ADDRESS)Address, &Local);
        return LxInetCopyAddressOut(Socket, 0, 0, FALSE, &Local, Call->Args[1], Call->Args[2]);
    }
    return LxInetCopyAddressOut(Socket,
                                Address->Address[0].Address[0].in_addr,
                                Address->Address[0].Address[0].sin_port,
                                Socket->PeerLoopbackV6 || (Address->Address[0].Address[0].in_addr == 0x0100007F), NULL,
                                Call->Args[1], Call->Args[2]);
}

LONG64
LxInetSendmsg(
    _In_ PLX_FILE File,
    _In_ PLX_MSGHDR Header,
    _In_ BOOLEAN KernelIov,
    _In_ ULONG Flags)
{
    PLX_INET_SOCKET Socket = File->Object;
    TA_IP_ADDRESS Destination;
    PLX_IOVEC Vectors;
    ULONG64 Total, Done = 0;
    PUCHAR Bounce;
    LONG64 Result, Deadline;

    if ((Socket->Type == LX_SOCK_DGRAM) && Socket->PeerValid)
    {
        Result = LxInetTakeError(File, Socket);
        if (Result != 0)
            return -Result;
    }
    if (Socket->ShutWrite)
        return ((Flags & LX_MSG_NOSIGNAL) || (Socket->Type != LX_SOCK_STREAM)) ? -LX_EPIPE : LxWriteFailed(LX_EPIPE);

    if (Socket->Type == LX_SOCK_DGRAM)
    {
        ULONG Address;
        USHORT Port;
        BOOLEAN LoopbackV6;

        if ((Header->Name != 0) && (Header->NameLength != 0))
        {
            LONG Error = LxInetParseAddress(Socket, Header->Name, (ULONG)Header->NameLength, TRUE, &Address, &Port, &LoopbackV6, NULL);

            if (Error != 0)
                return Error;
            if (Port == 0)
                return -LX_EINVAL;
        }
        else if (Socket->PeerValid)
        {
            Address = Socket->PeerAddress;
            Port = Socket->PeerPort;
        }
        else
        {
            return -LX_EDESTADDRREQ;
        }
        if (LxInetOffHost(Socket->BoundAddress, Address))
            return -LX_EINVAL;
        if (Socket->State == LX_INET_CREATED)
        {
            LONG Error;

            LxInetLock(Socket);
            Error = (Socket->State == LX_INET_CREATED) ? LxInetBindAddress(Socket, Socket->BoundAddress, 0, NULL) : 0;
            LxInetUnlock(Socket);
            if (Error != 0)
                return Error;
        }
        LxInetSetAddress(&Destination, Address, Port);
    }
    else if (Socket->State != LX_INET_CONNECTED)
    {
        return (Socket->State == LX_INET_CONNECTING) ? -LX_EAGAIN : LxWriteFailed(LX_ENOTCONN) ;
    }

    Result = LxSocketGatherIov(Header, KernelIov, &Vectors, &Total);
    if (Result != 0)
        return Result;
    if ((Socket->Type == LX_SOCK_DGRAM) && (Total > 65507))
    {
        LxFree(Vectors);
        return -LX_EMSGSIZE;
    }

    Bounce = LxAllocPaged((SIZE_T)min(max(Total, 1), LX_INET_CHUNK));
    if (Bounce == NULL)
    {
        LxFree(Vectors);
        return -LX_ENOMEM;
    }

    Deadline = LxSocketDeadline(Socket->SendTimeout);
    do
    {
        ULONG Chunk = (ULONG)min(Total - Done, LX_INET_CHUNK);
        LONG64 Sent;

        Result = LxSocketCopyIn(Vectors, Header->IovLength, Done, Bounce, Chunk);
        if (Result != 0)
            break;
        Sent = LxInetTransfer(File, Socket, TRUE, Bounce, Chunk, Flags, Deadline,
                              (Socket->Type == LX_SOCK_DGRAM) ? &Destination : NULL, NULL);
        if (Sent < 0)
        {
            Result = Sent;
            break;
        }
        Done += (ULONG64)Sent;
        if ((Sent == 0) || (((ULONG)Sent < Chunk) && LxInetNonBlocking(File, Flags)))
            break;
    } while (Done < Total);

    LxFreePaged(Bounce);
    LxFree(Vectors);
    if (Done != 0)
        return (LONG64)Done;
    if (((Result == -LX_EPIPE) || (Result == -LX_ECONNRESET)) && (Socket->Type == LX_SOCK_STREAM))
        return (Flags & LX_MSG_NOSIGNAL) ? Result : LxWriteFailed((LONG)-Result);
    return Result;
}

static
LONG64
LxInetDeliverPktinfo(
    _In_ PLX_INET_SOCKET Socket,
    _Inout_ PLX_MSGHDR Header)
{
    PLX_INET_OPTION Option;
    struct
    {
        ULONG64 Length;
        LONG Level;
        LONG Type;
        LONG Index;
        ULONG SpecificDestination;
        ULONG Address;
        ULONG Pad;
    } Message;
    ULONG64 Available = Header->ControlLength;
    LONG64 Result;

    Header->ControlLength = 0;
    if ((Socket->Type != LX_SOCK_DGRAM) || (Socket->Family != LX_AF_INET) ||
        (Socket->BoundAddress == 0) || (Header->Control == 0))
    {
        return 0;
    }
    Option = LxInetFindOption(Socket, LX_IPPROTO_IP, LX_IP_PKTINFO);
    if ((Option == NULL) || (Option->Value == 0))
        return 0;
    if (Available < sizeof(Message))
    {
        Header->Flags |= LX_MSG_CTRUNC;
        return 0;
    }

    RtlZeroMemory(&Message, sizeof(Message));
    Message.Length = sizeof(LX_CMSGHDR) + 3 * sizeof(ULONG);
    Message.Level = LX_IPPROTO_IP;
    Message.Type = LX_IP_PKTINFO;
    Message.Index = (LONG)Socket->BoundIndex;
    Message.SpecificDestination = Socket->BoundAddress;
    Message.Address = Socket->BoundAddress;
    Result = LxCopyToUser(Header->Control, &Message, sizeof(Message));
    if (Result == 0)
        Header->ControlLength = sizeof(Message);
    return Result;
}

LONG64
LxInetRecvmsg(
    _In_ PLX_FILE File,
    _Inout_ PLX_MSGHDR Header,
    _In_ BOOLEAN KernelIov,
    _In_ ULONG Flags)
{
    PLX_INET_SOCKET Socket = File->Object;
    TA_IP_ADDRESS Source;
    PLX_IOVEC Vectors;
    ULONG64 Total, Done = 0;
    BOOLEAN Truncated = FALSE;
    PUCHAR Bounce;
    BOOLEAN Drained;
    LONG64 Result, Deadline;

    Flags &= ~LX_INET_GATE_HELD;
    if ((Flags & LX_MSG_OOB) && (Socket->Type != LX_SOCK_STREAM))
        return -LX_EINVAL;
    /* Urgent data is either there or the call fails; it is never waited for */
    if (Flags & LX_MSG_OOB)
        Flags |= LX_MSG_DONTWAIT;
    if ((Socket->Type == LX_SOCK_STREAM) && (Socket->State != LX_INET_CONNECTED))
        return -LX_ENOTCONN;
    if ((Socket->Type == LX_SOCK_DGRAM) && (Socket->Error != 0))
    {
        Result = InterlockedExchange(&Socket->Error, 0);
        if (Result != 0)
            return -Result;
    }
    Drained = Socket->ShutRead && (Socket->Type == LX_SOCK_DGRAM);
    if (Socket->ShutRead && !Drained)
        return 0;
    /* TODO: a blocking read on a datagram socket that was never bound fails instead of waiting */
    if ((Socket->Type == LX_SOCK_DGRAM) && (Socket->State == LX_INET_CREATED) && IsListEmpty(&Socket->Carried) &&
        LxInetNonBlocking(File, Flags))
    {
        return -LX_EAGAIN;
    }

    Result = LxSocketGatherIov(Header, KernelIov, &Vectors, &Total);
    if (Result != 0)
        return Result;

    Bounce = LxAllocPaged((SIZE_T)((Socket->Type == LX_SOCK_DGRAM) ? 65536 : min(max(Total, 1), LX_INET_CHUNK)));
    if (Bounce == NULL)
    {
        LxFree(Vectors);
        return -LX_ENOMEM;
    }

    RtlZeroMemory(&Source, sizeof(Source));
    Deadline = LxSocketDeadline(Socket->RecvTimeout);
    do
    {
        ULONG Chunk = (Socket->Type == LX_SOCK_DGRAM) ? 65536 : (ULONG)min(Total - Done, LX_INET_CHUNK);
        LONG64 Received;

        Received = LxInetTransfer(File, Socket, FALSE, Bounce, Chunk,
                                  (Drained || ((Done != 0) && !(Flags & LX_MSG_WAITALL))) ? (Flags | LX_MSG_DONTWAIT) :
                                                                                           Flags,
                                  Deadline, (Socket->Type == LX_SOCK_DGRAM) ? &Source : NULL, &Truncated);
        if ((Received == -LX_ECONNREFUSED) && (Socket->Type == LX_SOCK_DGRAM))
        {
            LONG Error;

            /* A report that a datagram this socket sent reached no listener: only a connected socket hears of it */
            if (Flags & LX_MSG_PEEK)
                LxInetSiftQueue(File, Socket);
            else if (Socket->PeerValid && LxInetFromPeer(Socket, &Source))
                InterlockedExchange(&Socket->Error, LX_ECONNREFUSED);
            Error = InterlockedExchange(&Socket->Error, 0);
            if (Error != 0)
            {
                Result = -Error;
                break;
            }
            continue;
        }
        if (Received < 0)
        {
            /* A datagram socket shut for reading still hands out what is queued, then reads as ended */
            Result = (Drained && (Received == -LX_EAGAIN) && !LxInetNonBlocking(File, Flags)) ? 0 : Received;
            break;
        }
        if ((Socket->Type == LX_SOCK_DGRAM) && (Socket->QueuedAtConnect != 0) && !(Flags & LX_MSG_PEEK))
        {
            Socket->QueuedAtConnect -= min(Socket->QueuedAtConnect, (ULONG)Received);
        }
        else if ((Socket->Type == LX_SOCK_DGRAM) && Socket->PeerValid && (Socket->QueuedAtConnect == 0) &&
                 ((((PLX_SOCKADDR_IN)&Source)->Address != Socket->PeerAddress) ||
                  (((PLX_SOCKADDR_IN)&Source)->Port != Socket->PeerPort)))
        {
            if (Flags & LX_MSG_PEEK)
                LxInetSiftQueue(File, Socket);
            Truncated = FALSE;
            continue;
        }
        if (Socket->Type == LX_SOCK_DGRAM)
        {
            if ((ULONG64)Received > Total)
                Truncated = TRUE;
            Result = LxSocketCopyOut(Vectors, Header->IovLength, 0, Bounce, (ULONG)min((ULONG64)Received, Total));
            if (Result == 0)
                Done = (Flags & LX_MSG_TRUNC) ? (ULONG64)Received : min((ULONG64)Received, Total);
            break;
        }
        if (Received == 0)
            break;
        Result = LxSocketCopyOut(Vectors, Header->IovLength, Done, Bounce, (ULONG)Received);
        if (Result != 0)
            break;
        Done += (ULONG64)Received;
        if ((Flags & LX_MSG_PEEK) || !(Flags & LX_MSG_WAITALL))
            break;
    } while (Done < Total);

    LxFreePaged(Bounce);
    LxFree(Vectors);

    Header->Flags = (Truncated ? LX_MSG_TRUNC : 0) | (Flags & LX_MSG_OOB);
    if ((Done == 0) && (Result != 0))
    {
        Header->ControlLength = 0;
        return ((Flags & LX_MSG_OOB) && (Result == -LX_EAGAIN)) ? -LX_EINVAL : Result;
    }
    Result = LxInetDeliverPktinfo(Socket, Header);
    if (Result != 0)
        return Result;
    if ((Header->Name != 0) && (Header->NameLength > 0))
    {
        UCHAR Buffer[sizeof(LX_SOCKADDR_IN6)];
        ULONG Length;

        if (Socket->Type == LX_SOCK_DGRAM)
            Length = LxInetFormatAddress(Socket, ((PLX_SOCKADDR_IN)&Source)->Address,
                                         ((PLX_SOCKADDR_IN)&Source)->Port, FALSE, Buffer);
        else if (LxInetStream6(Socket))
        {
            Length = sizeof(Socket->Peer6);
            RtlCopyMemory(Buffer, &Socket->Peer6, Length);
        }
        else
            Length = LxInetFormatAddress(Socket, Socket->PeerAddress, Socket->PeerPort, Socket->PeerLoopbackV6, Buffer);
        Result = LxCopyToUser(Header->Name, Buffer, min((ULONG)Header->NameLength, Length));
        if (Result != 0)
            return Result;
        Header->NameLength = (LONG)Length;
    }
    else
    {
        Header->NameLength = 0;
    }
    return (LONG64)Done;
}

LONG64
LxInetShutdown(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File)
{
    PLX_INET_SOCKET Socket = File->Object;
    ULONG How = (ULONG)Call->Args[1];
    AFD_DISCONNECT_INFO Disconnect = { AFD_DISCONNECT_SEND };
    NTSTATUS Status;

    if (How > LX_SHUT_RDWR)
        return -LX_EINVAL;
    if ((Socket->Type == LX_SOCK_STREAM) ? (Socket->State != LX_INET_CONNECTED) : !Socket->PeerValid)
        return -LX_ENOTCONN;

    if ((How == LX_SHUT_RD) || (How == LX_SHUT_RDWR))
        Socket->ShutRead = TRUE;
    if ((How == LX_SHUT_WR) || (How == LX_SHUT_RDWR))
        Socket->ShutWrite = TRUE;

    /* The driver resets a connection that has data for a receive side that was shut, a Linux peer must not see that */
    /* TODO: data that comes after both sides were shut resets the connection */
    if ((Socket->Type == LX_SOCK_STREAM) && (How != LX_SHUT_RD))
    {
        Disconnect.Timeout.QuadPart = -10000000LL;
        Status = LxAfdIoctl(Socket, IOCTL_AFD_DISCONNECT, &Disconnect, sizeof(Disconnect), NULL, 0, NULL);
        if (!NT_SUCCESS(Status) && (Status != STATUS_INVALID_CONNECTION))
            DPRINT1("Linux socket shutdown failed: 0x%08lx\n", Status);
    }
    LxPollWake(&Socket->Poll, LX_POLLIN | LX_POLLOUT | LX_POLLRDHUP | ((How == LX_SHUT_RDWR) ? LX_POLLHUP : 0));
    return 0;
}

static
PLX_INET_OPTION
LxInetFindOption(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Level,
    _In_ ULONG Name)
{
    ULONG Index;

    for (Index = 0; Index < Socket->OptionCount; Index++)
    {
        if ((Socket->Options[Index].Level == Level) && (Socket->Options[Index].Name == Name))
            return &Socket->Options[Index];
    }
    return NULL;
}

static
BOOLEAN
LxInetKnownOption(
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Level,
    _In_ ULONG Name,
    _Out_ PLONG Default)
{
    *Default = 0;
    switch (Level)
    {
        case LX_SOL_SOCKET:
            switch (Name)
            {
                case LX_SO_RCVBUF:
                case LX_SO_SNDBUF:
                    *Default = LX_INET_BUFFER;
                    return TRUE;
                case LX_SO_RCVLOWAT:
                case LX_SO_SNDLOWAT:
                    *Default = 1;
                    return TRUE;
                case LX_SO_KEEPALIVE:
                case LX_SO_BROADCAST:
                case LX_SO_DEBUG:
                case LX_SO_PRIORITY:
                case LX_SO_REUSEPORT:
                case LX_SO_TIMESTAMP:
                case LX_SO_TIMESTAMPNS:
                case LX_SO_MARK:
                case LX_SO_BINDTOIFINDEX:
                case LX_SO_PASSCRED:
                case LX_SO_PASSSEC:
                    return TRUE;
            }
            return FALSE;

        case LX_IPPROTO_TCP:
            if (Socket->Type != LX_SOCK_STREAM)
                return FALSE;
            switch (Name)
            {
                case LX_TCP_MAXSEG:
                    *Default = 536;
                    return TRUE;
                case LX_TCP_KEEPIDLE:
                    *Default = 7200;
                    return TRUE;
                case LX_TCP_KEEPINTVL:
                    *Default = 75;
                    return TRUE;
                case LX_TCP_KEEPCNT:
                    *Default = 9;
                    return TRUE;
                case LX_TCP_SYNCNT:
                    *Default = 6;
                    return TRUE;
                case LX_TCP_LINGER2:
                    *Default = 60;
                    return TRUE;
                case LX_TCP_NODELAY:
                case LX_TCP_CORK:
                case LX_TCP_DEFER_ACCEPT:
                case LX_TCP_WINDOW_CLAMP:
                case LX_TCP_QUICKACK:
                case LX_TCP_USER_TIMEOUT:
                case LX_TCP_FASTOPEN:
                case LX_TCP_NOTSENT_LOWAT:
                case LX_TCP_FASTOPEN_CONNECT:
                    return TRUE;
            }
            return FALSE;

        case LX_IPPROTO_IP:
            switch (Name)
            {
                case LX_IP_TTL:
                    *Default = 64;
                    return TRUE;
                case LX_IP_MULTICAST_TTL:
                case LX_IP_MULTICAST_LOOP:
                    *Default = 1;
                    return TRUE;
                case LX_IP_TOS:
                case LX_IP_PKTINFO:
                case LX_IP_MTU_DISCOVER:
                case LX_IP_RECVERR:
                case LX_IP_RECVTTL:
                case LX_IP_RECVTOS:
                case LX_IP_FREEBIND:
                case LX_IP_BIND_ADDRESS_NO_PORT:
                case LX_IP_TRANSPARENT:
                case LX_IP_RECVFRAGSIZE:
                case LX_IP_MULTICAST_ALL:
                case LX_IP_UNICAST_IF:
                    return TRUE;
            }
            return FALSE;

        case LX_IPPROTO_IPV6:
            if (Socket->Family != LX_AF_INET6)
                return FALSE;
            switch (Name)
            {
                case LX_IPV6_UNICAST_HOPS:
                    *Default = 64;
                    return TRUE;
                case LX_IPV6_MULTICAST_HOPS:
                case LX_IPV6_MULTICAST_LOOP:
                    *Default = 1;
                    return TRUE;
                case LX_IPV6_V6ONLY:
                case LX_IPV6_MTU_DISCOVER:
                case LX_IPV6_RECVERR:
                case LX_IPV6_RECVPKTINFO:
                case LX_IPV6_TCLASS:
                case LX_IPV6_RECVHOPLIMIT:
                case LX_IPV6_RECVTCLASS:
                case LX_IPV6_UNICAST_IF:
                case LX_IPV6_RECVFRAGSIZE:
                case LX_IPV6_FREEBIND:
                    return TRUE;
            }
            return FALSE;
    }
    return FALSE;
}

LONG64
LxInetSetsockopt(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File)
{
    PLX_INET_SOCKET Socket = File->Object;
    ULONG Level = (ULONG)Call->Args[1], Name = (ULONG)Call->Args[2];
    PLX_INET_OPTION Option;
    LONG Value = 0, Default;
    LONG64 Result;

    if (Level == LX_SOL_SOCKET)
    {
        switch (Name)
        {
            case LX_SO_REUSEADDR:
                Result = LxSockoptInt(Call->Args[3], Call->Args[4], &Value);
                if (Result == 0)
                    Socket->ReuseAddress = (Value != 0);
                return Result;

            case LX_SO_RCVTIMEO_OLD:
            case LX_SO_RCVTIMEO_NEW:
            case LX_SO_SNDTIMEO_OLD:
            case LX_SO_SNDTIMEO_NEW:
            {
                LX_TIMEVAL Timeval;

                if (Call->Args[4] < sizeof(Timeval))
                    return -LX_EINVAL;
                Result = LxCopyFromUser(&Timeval, Call->Args[3], sizeof(Timeval));
                if (Result != 0)
                    return Result;
                if ((Name == LX_SO_RCVTIMEO_OLD) || (Name == LX_SO_RCVTIMEO_NEW))
                    return LxSocketTimeout(&Timeval, &Socket->RecvTimeout);
                return LxSocketTimeout(&Timeval, &Socket->SendTimeout);
            }

            case LX_SO_LINGER:
            case LX_SO_RCVBUFFORCE:
            case LX_SO_SNDBUFFORCE:
            case 25:
            case 26:
            case 27:
            case 44:
            case 50:
                return 0;
        }
    }
    if ((Level == LX_IPPROTO_IP) && ((Name == LX_IP_ADD_MEMBERSHIP) || (Name == LX_IP_DROP_MEMBERSHIP) ||
                                     (Name == LX_IP_MULTICAST_IF)))
        return 0;
    if ((Level == LX_IPPROTO_IPV6) && ((Name == LX_IPV6_JOIN_GROUP) || (Name == LX_IPV6_LEAVE_GROUP)))
        return 0;
    if ((Level == LX_IPPROTO_TCP) && (Name == LX_TCP_CONGESTION))
        return 0;

    if (!LxInetKnownOption(Socket, Level, Name, &Default))
    {
        DPRINT1("Linux socket option level %lu name %lu is not supported\n", Level, Name);
        return -LX_ENOPROTOOPT;
    }
    Result = LxSockoptInt(Call->Args[3], Call->Args[4], &Value);
    if (Result != 0)
        return Result;
    if ((Level == LX_SOL_SOCKET) && ((Name == LX_SO_RCVBUF) || (Name == LX_SO_SNDBUF)))
        Value = (LONG)max(min((LONG64)Value * 2, 64 * 1024 * 1024), 2304);

    LxInetLock(Socket);
    if (LxInetStream6(Socket) && Level == LX_IPPROTO_IPV6 && Name == LX_IPV6_V6ONLY)
    {
        if (Socket->State != LX_INET_CREATED)
            Result = -LX_EINVAL;
        else
            Socket->V6Only = Value != 0;
        LxInetUnlock(Socket);
        return Result;
    }
    Option = LxInetFindOption(Socket, Level, Name);
    if ((Option == NULL) && (Socket->OptionCount < LX_INET_OPTIONS))
    {
        Option = &Socket->Options[Socket->OptionCount++];
        Option->Level = Level;
        Option->Name = Name;
    }
    if (Option != NULL)
        Option->Value = Value;
    LxInetUnlock(Socket);
    return 0;
}

static
VOID
LxInetMptcpPath(
    _In_ const MP_PATH_INFO *Path,
    _Out_ LX_MPTCP_SUBFLOW *Flow,
    _Out_ LX_TCP_PATH_INFO *Tcp)
{
    RtlZeroMemory(Flow, sizeof(*Flow));
    Flow->Id = Path->Id;
    if (Path->Ipv6)
    {
        Flow->Local.V6.Family = Flow->Remote.V6.Family = LX_AF_INET6;
        Flow->Local.V6.Port = Path->LocalPort;
        Flow->Remote.V6.Port = Path->RemotePort;
        RtlCopyMemory(Flow->Local.V6.Address, Path->Local, sizeof(Path->Local));
        RtlCopyMemory(Flow->Remote.V6.Address, Path->Remote, sizeof(Path->Remote));
    }
    else
    {
        Flow->Local.V4.Family = Flow->Remote.V4.Family = LX_AF_INET;
        Flow->Local.V4.Port = Path->LocalPort;
        Flow->Remote.V4.Port = Path->RemotePort;
        RtlCopyMemory(&Flow->Local.V4.Address, Path->Local, sizeof(ULONG));
        RtlCopyMemory(&Flow->Remote.V4.Address, Path->Remote, sizeof(ULONG));
    }

    RtlZeroMemory(Tcp, sizeof(*Tcp));
    Tcp->State = LX_TCP_ESTABLISHED;
    Tcp->Retries = Path->Retries;
    Tcp->SendMss = Path->Mss;
    Tcp->ReceiveMss = Path->Mss;
    Tcp->AdvertisedMss = Path->Mss;
    Tcp->Rto = Path->Rto;
    Tcp->Rtt = Path->Rtt;
    Tcp->RttVariance = Path->RttVariance;
    Tcp->MaxPacingRate = MAXULONGLONG;
    Tcp->PacingRate = MAXULONGLONG;
    if (Path->Rtt && Path->Mss && (Path->Cwnd || Path->Unacked))
    {
        ULONG64 Window = (ULONG64)max(Path->Cwnd, Path->Unacked) * Path->Mss;
        ULONG Ratio = Path->Cwnd < Path->Ssthresh / 2 ? 200 : 120;

        ASSERT(Window <= (ULONG64)MAXULONG + Path->Mss);
        Tcp->PacingRate = Window * Ratio * 10000 / Path->Rtt;
    }
    Tcp->Cwnd = Path->Cwnd;
    Tcp->SendThreshold = Path->Ssthresh;
    Tcp->Unacked = Path->Unacked;
    Tcp->Times[0] = Path->Traffic.LastSent;
    Tcp->Times[2] = Path->Traffic.LastReceived;
    Tcp->Times[3] = Path->Traffic.LastAck;
    Tcp->ReceiveSpace = Path->ReceiveWindow;
    Tcp->TotalRetrans = Path->Traffic.Retransmits;
    Tcp->BytesAcked = Path->Traffic.Acked;
    Tcp->BytesReceived = Path->Traffic.Received;
    Tcp->SegmentsOut = Path->Traffic.SegmentsOut;
    Tcp->SegmentsIn = Path->Traffic.SegmentsIn;
    Tcp->Pending = Path->Pending;
    Tcp->DataIn = Path->Traffic.DataIn;
    Tcp->DataOut = Path->Traffic.DataOut;
    Tcp->BytesSent = Path->Traffic.Sent;
    Tcp->BytesRetransmitted = Path->Traffic.Retransmitted;
    Tcp->SendWindow = Path->SendWindow;
    Tcp->ReceiveWindow = Path->ReceiveWindow;
}

static
LONG64
LxInetMptcpArray(
    _In_ PLX_CALL Call,
    _In_ const MP_SOCKET_INFO *Snapshot,
    _In_ ULONG Name,
    _Inout_ LX_MPTCP_FULL *Full)
{
    LX_MPTCP_SUBFLOW Flow;
    LX_TCP_PATH_INFO Tcp;
    LX_MPTCP_HEADER Header;
    ULONG64 Buffer = Call->Args[3];
    LONG Length;
    ULONG Used, Index;
    LONG64 Result;

    ASSERT(Snapshot->Count <= RTL_NUMBER_OF(Snapshot->Paths));
    Result = LxCopyFromUser(&Length, Call->Args[4], sizeof(Length));
    if (Result != 0)
        return Result;
    if (Name == LX_MPTCP_FULL_INFO)
    {
        if (Length < (LONG)FIELD_OFFSET(LX_MPTCP_FULL, Info))
            return -LX_EINVAL;
        Result = LxCopyFromUser(Full, Buffer, FIELD_OFFSET(LX_MPTCP_FULL, Info));
        if (Result != 0)
            return Result;
        if (Full->TcpKernelSize || Full->PathKernelSize || Full->Count)
            return -LX_EINVAL;
        Full->Count = Snapshot->Count;
        Full->TcpKernelSize = sizeof(Tcp);
        Full->PathKernelSize = sizeof(Flow);
        Full->TcpUserSize = min(Full->TcpUserSize, sizeof(Tcp));
        Full->PathUserSize = min(Full->PathUserSize, sizeof(Flow));
        for (Index = 0; Index < min(Full->Count, Full->Capacity); ++Index)
        {
            ULONG TcpOffset = Index * Full->TcpUserSize;
            ULONG PathOffset = Index * Full->PathUserSize;

            if (Full->Tcp + TcpOffset < Full->Tcp || Full->Paths + PathOffset < Full->Paths)
                return -LX_EFAULT;
            LxInetMptcpPath(&Snapshot->Paths[Index], &Flow, &Tcp);
            if (Full->TcpUserSize)
                Result = LxCopyToUser(Full->Tcp + TcpOffset, &Tcp, Full->TcpUserSize);
            if (Result == 0 && Full->PathUserSize)
                Result = LxCopyToUser(Full->Paths + PathOffset, &Flow, Full->PathUserSize);
            if (Result != 0)
                return Result;
        }
        Used = min((ULONG)Length, sizeof(*Full));
        Result = LxCopyToUser(Buffer, Full, Used);
    }
    else
    {
        if (Length < (LONG)sizeof(Header))
            return -LX_EINVAL;
        Result = LxCopyFromUser(&Header, Buffer, sizeof(Header));
        if (Result != 0)
            return Result;
        if (Header.HeaderSize < sizeof(Header) || Header.HeaderSize > (ULONG)Length || Header.Count || Header.KernelSize)
            return -LX_EINVAL;
        Header.Count = Snapshot->Count;
        Header.KernelSize = Name == LX_MPTCP_TCPINFO ? sizeof(Tcp) : 2 * sizeof(Flow.Local);
        Header.UserSize = min(Header.UserSize, Header.KernelSize);
        Used = Header.HeaderSize;
        for (Index = 0; Index < Header.Count && Header.UserSize && Header.UserSize <= (ULONG)Length - Used; ++Index)
        {
            const VOID *Row = Name == LX_MPTCP_TCPINFO ? (const VOID *)&Tcp : (const VOID *)&Flow.Local;

            if (Buffer + Used < Buffer)
                return -LX_EFAULT;
            LxInetMptcpPath(&Snapshot->Paths[Index], &Flow, &Tcp);
            Result = LxCopyToUser(Buffer + Used, Row, Header.UserSize);
            if (Result != 0)
                return Result;
            Used += Header.UserSize;
        }
        Result = LxCopyToUser(Buffer, &Header, sizeof(Header));
    }
    if (Result == 0)
        Result = LxCopyToUser(Call->Args[4], &Used, sizeof(Used));
    return Result;
}

static
LONG64
LxInetMptcpOption(
    _In_ PLX_CALL Call,
    _In_ PLX_INET_SOCKET Socket,
    _In_ ULONG Name)
{
    MP_SOCKET_INFO Snapshot;
    LX_MPTCP_FULL Full;
    LX_MPTCP_SOCKET_INFO *Info = &Full.Info;
    LONG Active = Socket->Protocol == LX_IPPROTO_MPTCP;
    LONG Error;

    RtlZeroMemory(&Snapshot, sizeof(Snapshot));
    if (Active && Socket->State == LX_INET_CONNECTED)
    {
        Error = LxInetMptcpSnapshot(Socket, &Snapshot);
        if (Error)
            return Error;
        Active = Snapshot.Established;
    }
    if (Call->Args[1] == LX_IPPROTO_TCP)
        return LxSockoptReturn(Call, &Active, sizeof(Active));
    if (!Active && Socket->Family == LX_AF_INET6)
        return -LX_ENOPROTOOPT;
    if (!Active || Name < LX_MPTCP_INFO || Name > LX_MPTCP_FULL_INFO)
        return -LX_EOPNOTSUPP;

    RtlZeroMemory(&Full, sizeof(Full));
    if (Socket->State != LX_INET_LISTENING && !Socket->MptcpUserspace)
    {
        MP_LIMITS Limits = MpPolicyRead(Socket->MptcpPolicy);

        Info->MaxSubflows = Limits.Subflows;
        Info->MaxAccepted = Limits.Accepted;
        MP_ENDPOINTS Endpoints;

        MpReadEndpoints(Socket->MptcpPolicy, &Endpoints);
        Info->LocalUsed = Snapshot.LocalUsed;
        for (ULONG i = 0; i < Endpoints.Count; ++i)
        {
            Info->MaxAnnounced += !!(Endpoints.Items[i].Flags & MP_ENDPOINT_SIGNAL);
            Info->MaxLocal += !!(Endpoints.Items[i].Flags & MP_ENDPOINT_SUBFLOW);
        }
    }
    Info->Total = Snapshot.Count;
    Info->Subflows = Snapshot.Count ? Snapshot.Count - 1 : 0;
    Info->Announced = Snapshot.Announced;
    Info->Accepted = Snapshot.Accepted;
    Info->Flags = Snapshot.Established ? LX_MPTCP_REMOTE_KEY_RECEIVED : 0;
    Info->Token = Snapshot.Token;
    Info->WriteSeq = Snapshot.SendNext;
    Info->SendUna = Snapshot.SendUna;
    Info->ReceiveNext = Snapshot.ReceiveNext;
    Info->Checksum = Snapshot.Checksum;
    Info->BytesSent = Snapshot.Sent;
    Info->BytesReceived = Snapshot.Received;
    Info->BytesAcked = Snapshot.Acked;
    Info->Retransmits = Snapshot.Retransmits;
    Info->BytesRetransmitted = Snapshot.Retransmitted;
    Info->LastDataSent = Snapshot.LastSent;
    Info->LastDataReceived = Snapshot.LastReceived;
    Info->LastAckReceived = Snapshot.LastAck;
    if (Name == LX_MPTCP_INFO)
        return LxSockoptReturn(Call, Info, sizeof(*Info));
    return LxInetMptcpArray(Call, &Snapshot, Name, &Full);
}

LONG64
LxInetGetsockopt(
    _In_ PLX_CALL Call,
    _In_ PLX_FILE File)
{
    PLX_INET_SOCKET Socket = File->Object;
    ULONG Level = (ULONG)Call->Args[1], Name = (ULONG)Call->Args[2];
    PLX_INET_OPTION Option;
    LONG Value, Default;

    if (Level == LX_SOL_SOCKET)
    {
        switch (Name)
        {
            case LX_SO_TYPE:
                Value = (LONG)Socket->Type;
                return LxSockoptReturn(Call, &Value, sizeof(Value));
            case LX_SO_DOMAIN:
                Value = (LONG)Socket->Family;
                return LxSockoptReturn(Call, &Value, sizeof(Value));
            case LX_SO_PROTOCOL:
                Value = (LONG)Socket->Protocol;
                return LxSockoptReturn(Call, &Value, sizeof(Value));
            case LX_SO_ERROR:
                Value = LxInetTakeError(File, Socket);
                return LxSockoptReturn(Call, &Value, sizeof(Value));
            case LX_SO_ACCEPTCONN:
                Value = (Socket->State == LX_INET_LISTENING);
                return LxSockoptReturn(Call, &Value, sizeof(Value));
            case LX_SO_BINDTODEVICE:
                /* TODO: binding a socket to one interface is not implemented, so no name is ever reported */
                Value = 0;
                return LxSockoptReturn(Call, &Value, 0);
            case LX_SO_REUSEADDR:
                Value = Socket->ReuseAddress;
                return LxSockoptReturn(Call, &Value, sizeof(Value));
            case LX_SO_LINGER:
            {
                LONG Linger[2] = { 0, 0 };

                return LxSockoptReturn(Call, Linger, sizeof(Linger));
            }
            case LX_SO_RCVTIMEO_OLD:
            case LX_SO_RCVTIMEO_NEW:
            case LX_SO_SNDTIMEO_OLD:
            case LX_SO_SNDTIMEO_NEW:
            {
                LX_TIMEVAL Timeval;
                LONG64 Timeout = ((Name == LX_SO_RCVTIMEO_OLD) || (Name == LX_SO_RCVTIMEO_NEW)) ?
                                 Socket->RecvTimeout : Socket->SendTimeout;

                Timeval.Seconds = Timeout / 10000000LL;
                Timeval.Microseconds = (Timeout % 10000000LL) / 10;
                return LxSockoptReturn(Call, &Timeval, sizeof(Timeval));
            }
        }
    }

    if (LxInetStream6(Socket) && Level == LX_IPPROTO_IPV6 && Name == LX_IPV6_V6ONLY)
    {
        LxInetLock(Socket);
        Value = Socket->V6Only;
        LxInetUnlock(Socket);
        return LxSockoptReturn(Call, &Value, sizeof(Value));
    }
    if (Socket->Type == LX_SOCK_STREAM && (Level == LX_SOL_MPTCP || (Level == LX_IPPROTO_TCP && Name == LX_TCP_IS_MPTCP)))
        return LxInetMptcpOption(Call, Socket, Name);
    if ((Level == LX_IPPROTO_TCP) && (Socket->Type == LX_SOCK_STREAM) && (Name == LX_TCP_CONGESTION))
    {
        static const CHAR Congestion[16] = "cubic";

        return LxSockoptReturn(Call, Congestion, sizeof(Congestion));
    }
    if ((Level == LX_IPPROTO_TCP) && (Socket->Type == LX_SOCK_STREAM) && (Name == LX_TCP_INFO))
    {
        UCHAR Info[LX_TCP_INFO_SIZE];
        ULONG Mss = 536;

        RtlZeroMemory(Info, sizeof(Info));
        LxInetLock(Socket);
        Option = LxInetFindOption(Socket, LX_IPPROTO_TCP, LX_TCP_MAXSEG);
        if (Option != NULL)
            Mss = (ULONG)Option->Value;
        Info[0] = (Socket->State == LX_INET_CONNECTED) ? LX_TCP_ESTABLISHED :
                  ((Socket->State == LX_INET_LISTENING) ? LX_TCP_LISTEN :
                   ((Socket->State == LX_INET_CONNECTING) ? LX_TCP_SYN_SENT : LX_TCP_CLOSE));
        LxInetUnlock(Socket);
        RtlCopyMemory(&Info[LX_TCP_INFO_SND_MSS], &Mss, sizeof(Mss));
        RtlCopyMemory(&Info[LX_TCP_INFO_RCV_MSS], &Mss, sizeof(Mss));
        RtlCopyMemory(&Info[LX_TCP_INFO_ADVMSS], &Mss, sizeof(Mss));
        return LxSockoptReturn(Call, Info, sizeof(Info));
    }

    if (!LxInetKnownOption(Socket, Level, Name, &Default))
    {
        DPRINT1("Linux socket option level %lu name %lu cannot be read\n", Level, Name);
        return -LX_ENOPROTOOPT;
    }
    LxInetLock(Socket);
    Option = LxInetFindOption(Socket, Level, Name);
    Value = (Option != NULL) ? Option->Value : Default;
    LxInetUnlock(Socket);
    return LxSockoptReturn(Call, &Value, sizeof(Value));
}

static
LONG64
LxInetRead(
    _In_ PLX_FILE File,
    _In_ ULONG64 Buffer,
    _In_ ULONG64 Length,
    _Inout_opt_ PLONG64 Offset)
{
    LX_MSGHDR Header;
    LX_IOVEC Vector;

    UNREFERENCED_PARAMETER(Offset);
    if (Length == 0)
        return 0;
    RtlZeroMemory(&Header, sizeof(Header));
    Vector.Base = Buffer;
    Vector.Length = Length;
    Header.Iov = (ULONG64)(ULONG_PTR)&Vector;
    Header.IovLength = 1;
    return LxInetRecvmsg(File, &Header, TRUE, 0);
}

static
LONG64
LxInetWrite(
    _In_ PLX_FILE File,
    _In_ ULONG64 Buffer,
    _In_ ULONG64 Length,
    _Inout_opt_ PLONG64 Offset)
{
    LX_MSGHDR Header;
    LX_IOVEC Vector;

    UNREFERENCED_PARAMETER(Offset);
    RtlZeroMemory(&Header, sizeof(Header));
    Vector.Base = Buffer;
    Vector.Length = Length;
    Header.Iov = (ULONG64)(ULONG_PTR)&Vector;
    Header.IovLength = 1;
    return LxInetSendmsg(File, &Header, TRUE, 0);
}

static
LONG64
LxInetIoctl(
    _In_ PLX_FILE File,
    _In_ ULONG Request,
    _In_ ULONG64 Argument)
{
    PLX_INET_SOCKET Socket = File->Object;
    AFD_INFO Info;
    LONG Value = 0;

    switch (Request)
    {
        case LX_FIONREAD:
            RtlZeroMemory(&Info, sizeof(Info));
            Info.InformationClass = AFD_INFO_RECEIVE_CONTENT_SIZE;
            if (NT_SUCCESS(LxAfdIoctl(Socket, IOCTL_AFD_GET_INFO, &Info, sizeof(Info), &Info, sizeof(Info), NULL)))
                Value = (LONG)Info.Information.Ulong;
            Value += (LONG)Socket->CarriedBytes;
            return LxCopyToUser(Argument, &Value, sizeof(Value));

        case LX_TIOCOUTQ:
            return LxCopyToUser(Argument, &Value, sizeof(Value));

        case LX_SIOCATMARK:
        {
            UCHAR Byte;

            if (Socket->Type != LX_SOCK_STREAM)
                return -LX_ENOTTY;
            /* FIXME: AFD keeps urgent data apart from the stream, so the mark is only seen once nothing else is queued */
            if (LxInetTransfer(File, Socket, FALSE, &Byte, sizeof(Byte), LX_MSG_OOB | LX_MSG_PEEK | LX_MSG_DONTWAIT,
                               LX_SOCKET_NO_DEADLINE, NULL, NULL) > 0)
            {
                RtlZeroMemory(&Info, sizeof(Info));
                Info.InformationClass = AFD_INFO_RECEIVE_CONTENT_SIZE;
                Value = NT_SUCCESS(LxAfdIoctl(Socket, IOCTL_AFD_GET_INFO, &Info, sizeof(Info), &Info, sizeof(Info), NULL)) &&
                        (Info.Information.Ulong == 0);
            }
            return LxCopyToUser(Argument, &Value, sizeof(Value));
        }

        case LX_FIONBIO:
        {
            LONG64 Result = LxCopyFromUser(&Value, Argument, sizeof(Value));

            if (Result != 0)
                return Result;
            if (Value)
                File->Flags |= LX_O_NONBLOCK;
            else
                File->Flags &= ~LX_O_NONBLOCK;
            return 0;
        }
    }
    return -LX_ENOTTY;
}

static
BOOLEAN
LxInetFromPeer(
    _In_ PLX_INET_SOCKET Socket,
    _In_ PTA_IP_ADDRESS Source)
{
    return (((PLX_SOCKADDR_IN)Source)->Address == Socket->PeerAddress) &&
           (((PLX_SOCKADDR_IN)Source)->Port == Socket->PeerPort);
}

/* Takes off the head of a datagram socket's queue what a read would never deliver: datagrams a connected socket
   got from another sender, and reports that a datagram it sent reached no listener, which become its pending error
   when they come from its peer. Returns whether anything was taken. */
static
BOOLEAN
LxInetSiftQueue(
    _In_ PLX_FILE File,
    _In_ PLX_INET_SOCKET Socket)
{
    ULONG Flags = LX_MSG_DONTWAIT | LX_INET_GATE_HELD;
    BOOLEAN Taken = FALSE;
    TA_IP_ADDRESS Source;
    BOOLEAN Truncated;
    LONG64 Result;
    UCHAR Byte;

    ASSERT(Socket->Type == LX_SOCK_DGRAM);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    KeWaitForSingleObject(&Socket->ReceiveGate, Executive, KernelMode, FALSE, NULL);
    for (;;)
    {
        RtlZeroMemory(&Source, sizeof(Source));
        Result = LxInetTransfer(File, Socket, FALSE, &Byte, sizeof(Byte), Flags | LX_MSG_PEEK, LX_SOCKET_NO_DEADLINE, &Source,
                                &Truncated);
        if (Result == -LX_ECONNREFUSED)
        {
            if (LxInetTransfer(File, Socket, FALSE, &Byte, sizeof(Byte), Flags, LX_SOCKET_NO_DEADLINE, &Source, &Truncated) !=
                -LX_ECONNREFUSED)
                break;
            if (Socket->PeerValid && LxInetFromPeer(Socket, &Source))
                InterlockedExchange(&Socket->Error, LX_ECONNREFUSED);
            Taken = TRUE;
            continue;
        }
        if ((Result < 0) || !Socket->PeerValid || (Socket->QueuedAtConnect != 0) || LxInetFromPeer(Socket, &Source))
            break;
        if (LxInetTransfer(File, Socket, FALSE, &Byte, sizeof(Byte), Flags, LX_SOCKET_NO_DEADLINE, &Source, &Truncated) < 0)
            break;
        Taken = TRUE;
    }
    KeSetEvent(&Socket->ReceiveGate, IO_NO_INCREMENT, FALSE);
    return Taken;
}

/* The error a connected datagram socket owes its next call, once */
static
LONG
LxInetTakeError(
    _In_ PLX_FILE File,
    _In_ PLX_INET_SOCKET Socket)
{
    /* TODO: this looks at the queue on every send of a connected datagram socket; AFD has no cheaper way to ask */
    if ((Socket->Type == LX_SOCK_DGRAM) && Socket->PeerValid)
        LxInetSiftQueue(File, Socket);
    return InterlockedExchange(&Socket->Error, 0);
}

static
ULONG
LxInetPoll(
    _In_ PLX_FILE File,
    _In_opt_ PLX_POLL_ENTRY Entry)
{
    PLX_INET_SOCKET Socket = File->Object;
    ULONG Mask, Current;
    NTSTATUS ReadStatus;

    if (Entry != NULL)
        LxPollAdd(&Socket->Poll, Entry);

    switch (Socket->State)
    {
        case LX_INET_CREATED:
        case LX_INET_BOUND:
            if (Socket->Type == LX_SOCK_STREAM)
            {
                Mask = LX_POLLOUT | LX_POLLWRNORM | LX_POLLHUP;
                if (Socket->Error != 0)
                    Mask |= LX_POLLERR;
                return Mask;
            }
            break;
        case LX_INET_CONNECTING:
            if (Entry != NULL)
                LxInetArmWith(Socket, LxInetCurrentEvents(Socket), FALSE);
            return 0;
    }

    Current = LxInetQueryEvents(Socket, &ReadStatus);
    Mask = LxInetMapEvents(Socket, Current);
    if ((Mask & LX_POLLIN) && (Socket->Type == LX_SOCK_DGRAM) &&
        ((Socket->PeerValid && (Socket->QueuedAtConnect == 0)) || (ReadStatus == STATUS_PORT_UNREACHABLE)) &&
        LxInetSiftQueue(File, Socket))
    {
        Current = LxInetCurrentEvents(Socket);
        Mask = LxInetMapEvents(Socket, Current);
    }
    if (!IsListEmpty(&Socket->Carried))
        Mask |= LX_POLLIN | LX_POLLRDNORM;
    if (Socket->State == LX_INET_LISTENING)
        Mask &= LX_POLLIN | LX_POLLRDNORM | LX_POLLERR;
    if (Socket->ShutRead)
        Mask |= LX_POLLIN | LX_POLLRDNORM | LX_POLLRDHUP;
    if (Socket->ShutRead && Socket->ShutWrite)
        Mask |= LX_POLLHUP;
    if (Socket->Error != 0)
        Mask |= LX_POLLERR;
    if ((Entry != NULL) && !Socket->Closing)
        LxInetArmWith(Socket, Current, FALSE);
    return Mask;
}

static
LONG
LxInetStat(
    _In_ PLX_FILE File,
    _Out_ PLX_STAT Stat)
{
    RtlZeroMemory(Stat, sizeof(*Stat));
    Stat->Mode = LX_S_IFSOCK | 0777;
    Stat->Nlink = 1;
    Stat->Ino = File->Ino;
    Stat->BlkSize = 4096;
    return 0;
}

static
VOID
LxInetRelease(
    _In_ PLX_FILE File)
{
    PLX_INET_SOCKET Socket = File->Object;
    KIRQL OldIrql;
    HANDLE Handle;
    MP_EVENT Event = {0};

    if (Socket == NULL)
        return;
    if (Socket->State == LX_INET_LISTENING && LxInetListenerAddress(Socket, &Event))
        Event.Kind = MpEventListenerClosed;
    LxInetReleasePort(Socket);
    KeAcquireSpinLock(&Socket->SelectLock, &OldIrql);
    Socket->Closing = TRUE;
    Handle = Socket->Handle;
    KeReleaseSpinLock(&Socket->SelectLock, OldIrql);
    ExWaitForRundownProtectionRelease(&Socket->EndpointRundown);
    ZwClose(Handle);
    if (Event.Kind)
        MpPublish(Socket->MptcpPolicy, &Event);
    KeWaitForSingleObject(&Socket->ReceiveGate, Executive, KernelMode, FALSE, NULL);
    while (!IsListEmpty(&Socket->Carried))
        LxFreePaged(CONTAINING_RECORD(RemoveHeadList(&Socket->Carried), LX_INET_CARRIED, Link));
    Socket->CarriedBytes = 0;
    KeSetEvent(&Socket->ReceiveGate, IO_NO_INCREMENT, FALSE);
    if (Socket->MptcpNetNs)
    {
        ASSERT(!Socket->JoinOnly);
        LxNsDereference(Socket->MptcpNetNs);
    }
    LxInetDereference(Socket);
}

const LX_SOCKET_OPS LxInetSocketOps =
{
    LxInetBind,
    LxInetListen,
    LxInetConnect,
    LxInetAccept,
    LxInetName,
    LxInetSendmsg,
    LxInetRecvmsg,
    LxInetShutdown,
    LxInetSetsockopt,
    LxInetGetsockopt
};
