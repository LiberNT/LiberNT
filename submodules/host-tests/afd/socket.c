/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sockets of the complete socket driver on a transport that the test plays
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"
#define IPHLPAPI_DLL_LINKAGE
#include <netioapi.h>

DRIVER_INITIALIZE DriverEntry;

static POBJECT_TYPE AnyType;
POBJECT_TYPE *ExEventObjectType = &AnyType;
POBJECT_TYPE *IoFileObjectType = &AnyType;

PDEVICE_OBJECT Afd, TransportDevice;
BOOLEAN MutexTaken, Caller32, CancelledBefore;
PIO_COMPLETION_ROUTINE OnCompletion;
LONG MapFailAfter = -1;
PVOID BadPage;
BOOLEAN MovePages;
VOID (*OnProbe)(const VOID *Address, SIZE_T Length);
PTEST_SOCKET Binding;
NTSTATUS BindStatus, HandleStatus;
PTEST_SOCKET Joining;
NTSTATUS ConnectStatus = STATUS_PENDING, RouteStatus;
SOCKADDR_INET RouteSource;
UCHAR OpenedName[64];
ULONG OpenedLength, OpenedShare;
LONG OpenAddresses;
UCHAR KernelBytes[64];
NTSTATUS OpenStatus, AssociateStatus, ListenStatus, AddressStatus;
ULONG AddressQuestions, OpenConnections;
USHORT WrongAddressLength;
VOID (*OnWait)(VOID);
VOID (*OnLock)(VOID);
ULONG HandleAttributes, HandlesClosed, MissingOutput;
PVOID BadHandle;
ULONG_PTR HandleBase;
ACCESS_MASK HandleAccess;
KPROCESSOR_MODE HandleMode, CallerMode = UserMode;
PKTIMER LastTimer;
TDI_ADD_ADDRESS_HANDLER_V2 OnNewAddress;
TDI_DEL_ADDRESS_HANDLER_V2 OnLostAddress;
static DRIVER_OBJECT AfdDriver, TransportDriver;
static LIST_ENTRY Connections = { &Connections, &Connections };

/* The lock of a socket is a mutex that its owner can take again */
VOID NTAPI
KeInitializeMutex(PRKMUTEX Mutex, ULONG Level)
{
    RtlZeroMemory(Mutex, sizeof(*Mutex));
    Mutex->Header.Type = MutantObject;
    Mutex->Header.SignalState = 1;
}

LONG NTAPI
KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    if (Mutex->Header.SignalState >= 1 || Mutex->OwnerThread != KeGetCurrentThread())
        HostFail("mutex %p released by someone who does not have it", Mutex);
    if (++Mutex->Header.SignalState == 1)
        Mutex->OwnerThread = NULL;
    return Mutex->Header.SignalState - 1;
}

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PRKMUTEX Mutex = Object;
    VOID (*Meanwhile)(VOID) = OnLock;

    if (Mutex->Header.Type != MutantObject)
    {
        if (Mutex->Header.SignalState <= 0 && OnWait)
            OnWait();
        if (Mutex->Header.SignalState <= 0)
            HostFail("wait for %p would never end", Object);
        return STATUS_SUCCESS;
    }
    OnLock = NULL;
    if (Meanwhile)
        Meanwhile();
    if (MutexTaken)
    {
        if (Timeout && !Timeout->QuadPart)
            return STATUS_TIMEOUT;
        HostFail("wait for the mutex %p would block", Object);
    }
    Mutex->Header.SignalState--;
    Mutex->OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI
IoIs32bitProcess(PIRP Irp)
{
    return Caller32;
}

KPROCESSOR_MODE NTAPI
ExGetPreviousMode(VOID)
{
    return UserMode;
}

PDEVICE_OBJECT NTAPI
IoGetRelatedDeviceObject(PFILE_OBJECT File)
{
    return File->DeviceObject;
}

/* A handle is the address of its object */
NTSTATUS NTAPI
ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                          POBJECT_HANDLE_INFORMATION Information)
{
    HandleAccess = Access;
    HandleMode = Mode;
    if (Handle == BadHandle)
        return STATUS_INVALID_HANDLE;
    *Object = (PVOID)((ULONG_PTR)Handle | HandleBase);
    ObReferenceObject(*Object);
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI
KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
{
    LastTimer = Timer;
    return KeSetTimerEx(Timer, DueTime, 0, Dpc);
}

static NTSTATUS
OpenConnection(PHANDLE Handle)
{
    PTEST_SOCKET Connection;

    if (OpenStatus)
        return OpenStatus;
    Connection = calloc(1, sizeof(*Connection));
    Connection->Queue = malloc(QUEUE_SIZE);
    Connection->Transport.DeviceObject = TransportDevice;
    InsertTailList(&Connections, &Connection->Link);
    OpenConnections++;
    *Handle = &Connection->Transport;
    return STATUS_SUCCESS;
}

/* The driver opens the address of a socket that is being bound, and the connections of a listener */
NTSTATUS NTAPI
ZwCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io, PLARGE_INTEGER Size,
             ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options, PVOID Ea, ULONG EaLength)
{
    PFILE_FULL_EA_INFORMATION Attribute = Ea;

    HOST_CHECK(Attributes->Attributes & OBJ_KERNEL_HANDLE);
    if (Joining && !strcmp(Attribute->EaName, TdiConnectionContext))
    {
        *Handle = &Joining->Transport;
        return STATUS_SUCCESS;
    }
    if (!Binding && !strcmp(Attribute->EaName, TdiConnectionContext))
        return OpenConnection(Handle);
    if (!Binding)
        HostFail("no file can be opened now");
    if (BindStatus)
        return BindStatus;
    if (!strcmp(Attribute->EaName, TdiTransportAddress))
    {
        OpenedLength = min(Attribute->EaValueLength, sizeof(OpenedName));
        RtlCopyMemory(OpenedName, Attribute->EaName + Attribute->EaNameLength + 1, OpenedLength);
        OpenedShare = Share;
    }
    OpenAddresses++;
    *Handle = &Binding->Transport;
    Io->Status = STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwClose(HANDLE Handle)
{
    PTEST_SOCKET Connection;
    PLIST_ENTRY Entry;

    HandlesClosed++;
    if (Binding && Handle == &Binding->Transport)
        OpenAddresses--;
    for (Entry = Connections.Flink; Entry != &Connections; Entry = Entry->Flink)
    {
        Connection = CONTAINING_RECORD(Entry, TEST_SOCKET, Link);
        if (Handle != &Connection->Transport)
            continue;
        HOST_CHECK(!Connection->Closed && !Connection->Associated && !Connection->Listen && !Connection->Connecting);
        HOST_CHECK(!Connection->Waiting && !Connection->Send && !Connection->Disconnecting);
        Connection->Closed = TRUE;
        OpenConnections--;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ObOpenObjectByPointer(PVOID Object, ULONG Attributes, PACCESS_STATE State, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode,
                      PHANDLE Handle)
{
    HOST_CHECK(Access == (GENERIC_READ | GENERIC_WRITE));
    HandleAttributes = Attributes;
    if (HandleStatus)
        return HandleStatus;
    if (Binding && Object == &Binding->Transport)
        OpenAddresses++;
    *Handle = Object;
    return STATUS_SUCCESS;
}

PEPROCESS NTAPI
IoGetRequestorProcess(PIRP Irp)
{
    return IoGetCurrentProcess();
}

/* Requests that the driver sends to its transport and waits for. Only those of listeners get an answer */
PIRP NTAPI
IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength,
                              BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK Io)
{
    PIRP Irp;

    if ((IsListEmpty(&Connections) && !Joining) || Device != TransportDevice || !Internal)
        return NULL;
    Irp = IoAllocateIrp(1, FALSE);
    if (!Irp)
        return NULL;
    Irp->UserIosb = Io;
    IoGetNextIrpStackLocation(Irp)->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    return Irp;
}

VOID NTAPI
DbgBreakPoint(VOID)
{
    HostFail("breakpoint");
}

NTSTATUS NTAPI
TdiRegisterPnPHandlers(PTDI_CLIENT_INTERFACE_INFO Info, ULONG Size, HANDLE *Handle)
{
    OnNewAddress = Info->AddAddressHandlerV2;
    OnLostAddress = Info->DelAddressHandlerV2;
    *Handle = Info;
    return STATUS_SUCCESS;
}

VOID NTAPI
ProbeForRead(const VOID *Address, SIZE_T Length, ULONG Alignment)
{
    if (OnProbe)
        OnProbe(Address, Length);
    if (Length && ((ULONG_PTR)Address & (Alignment - 1)))
        ExRaiseDatatypeMisalignment();
    if (Length && (ULONG_PTR)Address + Length < (ULONG_PTR)Address)
        ExRaiseAccessViolation();
}

VOID
ProbeSystem(const VOID *Address, SIZE_T Length)
{
    if ((const UCHAR *)Address >= KernelBytes && (const UCHAR *)Address < KernelBytes + sizeof(KernelBytes))
        ExRaiseAccessViolation();
}

static struct
{
    PMDL Mdl;
    PUCHAR Data;
} Moved[32];

static PUCHAR *
PlaceOf(PMDL Mdl)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Moved); Index++)
    {
        if (Moved[Index].Mdl == Mdl)
            return &Moved[Index].Data;
    }
    return NULL;
}

VOID NTAPI
MmProbeAndLockPages(PMDL Mdl, KPROCESSOR_MODE Mode, LOCK_OPERATION Operation)
{
    PVOID Address = MmGetMdlVirtualAddress(Mdl);
    PUCHAR *Place;

    if ((BadPage && Address == BadPage) || (ULONG_PTR)Address < 0x10000)
        ExRaiseStatus(STATUS_ACCESS_VIOLATION);
    if (OnProbe && Mode == UserMode)
        OnProbe(Address, MmGetMdlByteCount(Mdl));
    HOST_CHECK(!PlaceOf(Mdl));
    if (MovePages && Mode == UserMode)
    {
        Place = PlaceOf(NULL);
        if (!Place)
            HostFail("more buffers are locked than the test can move");
        *Place = malloc(MmGetMdlByteCount(Mdl));
        RtlCopyMemory(*Place, Address, MmGetMdlByteCount(Mdl));
        RtlFillMemory(Address, MmGetMdlByteCount(Mdl), 0xee);
        CONTAINING_RECORD(Place, __typeof__(Moved[0]), Data)->Mdl = Mdl;
    }
    Mdl->MdlFlags |= MDL_PAGES_LOCKED;
}

VOID NTAPI
MmUnlockPages(PMDL Mdl)
{
    PUCHAR *Place = PlaceOf(Mdl);

    HOST_CHECK(Mdl->MdlFlags & MDL_PAGES_LOCKED);
    if (Place)
    {
        RtlFillMemory(*Place, MmGetMdlByteCount(Mdl), 0xdd);
        free(*Place);
        CONTAINING_RECORD(Place, __typeof__(Moved[0]), Data)->Mdl = NULL;
    }
    Mdl->MdlFlags &= ~(MDL_PAGES_LOCKED | MDL_MAPPED_TO_SYSTEM_VA);
}

PVOID NTAPI
MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE Mode, MEMORY_CACHING_TYPE Type, PVOID Address, ULONG BugCheck, ULONG Priority)
{
    HOST_CHECK(Mdl->MdlFlags & (MDL_PAGES_LOCKED | MDL_SOURCE_IS_NONPAGED_POOL));
    if (MapFailAfter >= 0 && MapFailAfter-- == 0)
    {
        if (BugCheck)
            HostFail("a mapping that must not fail failed");
        return NULL;
    }
    Mdl->MappedSystemVa = PlaceOf(Mdl) ? *PlaceOf(Mdl) : MmGetMdlVirtualAddress(Mdl);
    Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    return Mdl->MappedSystemVa;
}

PVOID NTAPI
MmMapLockedPages(PMDL Mdl, KPROCESSOR_MODE Mode)
{
    return MmMapLockedPagesSpecifyCache(Mdl, Mode, MmCached, NULL, TRUE, HighPagePriority);
}

/* The transport */
static PTEST_SOCKET
SocketOfTransport(PFILE_OBJECT File)
{
    return CONTAINING_RECORD(File, TEST_SOCKET, Transport);
}

static NTSTATUS
CompleteTransport(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    IoSetCancelRoutine(Irp, NULL);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* An urgent byte is given alone and with a status of its own. The end comes behind all data, a waiting packet gets nothing else */
static NTSTATUS
ReadQueue(PTEST_SOCKET Socket, PIRP Irp, PULONG Count)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTDI_REQUEST_KERNEL_RECEIVE Request = (PTDI_REQUEST_KERNEL_RECEIVE)&Stack->Parameters;
    ULONG Length = min(Request->ReceiveLength, Socket->Tail - Socket->Head);
    NTSTATUS Status = STATUS_SUCCESS;

    *Count = 0;
    if (Socket->Head == Socket->Tail)
        return Socket->Ended ? Socket->EndStatus : STATUS_PENDING;
    if (!Length)
        return STATUS_SUCCESS;
    if (Socket->MarkCount && Socket->Marks[0] == Socket->Head)
    {
        Length = 1;
        Status = STATUS_RECEIVE_EXPEDITED;
    }
    else if (Socket->MarkCount)
    {
        Length = min(Length, Socket->Marks[0] - Socket->Head);
    }
    HOST_CHECK(Request->ReceiveLength <= MmGetMdlByteCount(Irp->MdlAddress));
    RtlCopyMemory(MmGetMdlVirtualAddress(Irp->MdlAddress), Socket->Queue + Socket->Head, Length);
    if (!(Request->ReceiveFlags & TDI_RECEIVE_PEEK))
    {
        Socket->Head += Length;
        if (Status == STATUS_RECEIVE_EXPEDITED)
            RtlMoveMemory(Socket->Marks, Socket->Marks + 1, --Socket->MarkCount * sizeof(Socket->Marks[0]));
    }
    *Count = Length;
    return Status;
}

static VOID
GiveToWaiting(PTEST_SOCKET Socket)
{
    PIRP Irp = Socket->Waiting;
    NTSTATUS Status;
    ULONG Count;

    if (!Irp)
        return;
    Status = ReadQueue(Socket, Irp, &Count);
    if (Status == STATUS_PENDING)
        return;
    Socket->Waiting = NULL;
    CompleteTransport(Irp, Status, Count);
}

VOID
CompleteWaiting(PTEST_SOCKET Socket, NTSTATUS Status, ULONG_PTR Information)
{
    PIRP Irp = Socket->Waiting;

    HOST_CHECK(Irp != NULL);
    if (!Irp)
        return;
    Socket->Waiting = NULL;
    CompleteTransport(Irp, Status, Information);
}

VOID
FinishSend(PTEST_SOCKET Socket, NTSTATUS Status)
{
    PIRP Irp = Socket->Send;

    HOST_CHECK(Irp != NULL);
    if (!Irp)
        return;
    Socket->Send = NULL;
    CompleteTransport(Irp, Status, Status ? 0 : MmGetMdlByteCount(Irp->MdlAddress));
}

VOID
FinishDisconnect(PTEST_SOCKET Socket, NTSTATUS Status)
{
    PIRP Irp = Socket->Disconnecting;

    HOST_CHECK(Irp != NULL);
    if (!Irp)
        return;
    Socket->Disconnecting = NULL;
    CompleteTransport(Irp, Status, 0);
}

VOID
AnswerConnect(PTEST_SOCKET Connection, NTSTATUS Status)
{
    PIRP Irp = Connection->Connecting;

    Connection->Connecting = NULL;
    Connection->Connected = NT_SUCCESS(Status);
    if (Connection->PeerBytes)
    {
        Connection->Return->UserData = Connection->Return->Options = (PVOID)Connection->PeerBytes;
        Connection->Return->UserDataLength = Connection->Return->OptionsLength = (LONG)strlen(Connection->PeerBytes);
    }
    CompleteTransport(Irp, Status, 0);
}

static VOID NTAPI
CancelTransport(PDEVICE_OBJECT Device, PIRP Irp)
{
    PTEST_SOCKET Socket = SocketOfTransport(IoGetCurrentIrpStackLocation(Irp)->FileObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    if (Socket->KeepWhenCancelled)
        return;
    if (Socket->Listen == Irp)
    {
        Socket->Listen = NULL;
        CompleteTransport(Irp, STATUS_CANCELLED, 0);
    }
    else if (Socket->Connecting == Irp)
        AnswerConnect(Socket, STATUS_CANCELLED);
    else if (Socket->Send == Irp)
        FinishSend(Socket, STATUS_CANCELLED);
    else if (Socket->Disconnecting == Irp)
        FinishDisconnect(Socket, STATUS_CANCELLED);
    else
    {
        HOST_CHECK(Socket->Waiting == Irp);
        CompleteWaiting(Socket, STATUS_CANCELLED, 0);
    }
}

static NTSTATUS
Hold(PIRP *Place, PIRP Irp)
{
    HOST_CHECK(!*Place);
    IoMarkIrpPending(Irp);
    *Place = Irp;
    IoSetCancelRoutine(Irp, CancelTransport);
    return STATUS_PENDING;
}

/* An abort takes back everything that waits, a graceful end comes behind the last send */
static NTSTATUS
DisconnectTransport(PTEST_SOCKET Socket, PIRP Irp)
{
    PTDI_REQUEST_KERNEL_DISCONNECT Request = (PTDI_REQUEST_KERNEL_DISCONNECT)&IoGetCurrentIrpStackLocation(Irp)->Parameters;

    Socket->Disconnects++;
    Socket->DisconnectFlags = (USHORT)Request->RequestFlags;
    Socket->DisconnectTimeout = *(PLARGE_INTEGER)Request->RequestSpecific;
    HOST_CHECK(Socket->DisconnectFlags == TDI_DISCONNECT_ABORT || Socket->DisconnectFlags == TDI_DISCONNECT_RELEASE);
    HOST_CHECK(!Socket->Disconnecting);
    if (Socket->PeerBytes)
    {
        Request->ReturnConnectionInformation->UserData = Request->ReturnConnectionInformation->Options = (PVOID)Socket->PeerBytes;
        Request->ReturnConnectionInformation->UserDataLength = (LONG)strlen(Socket->PeerBytes);
        Request->ReturnConnectionInformation->OptionsLength = (LONG)strlen(Socket->PeerBytes);
    }
    if (Socket->DisconnectFlags == TDI_DISCONNECT_ABORT)
    {
        Socket->Aborted = TRUE;
        if (Socket->Connecting)
            AnswerConnect(Socket, STATUS_CONNECTION_RESET);
        if (Socket->Send)
            FinishSend(Socket, STATUS_CONNECTION_RESET);
        if (Socket->Waiting)
            CompleteWaiting(Socket, STATUS_CONNECTION_RESET, 0);
    }
    else
    {
        HOST_CHECK(!Socket->Send && !Socket->Aborted);
    }
    if (Socket->HoldDisconnects)
        return Hold(&Socket->Disconnecting, Irp);
    return CompleteTransport(Irp, STATUS_SUCCESS, 0);
}

static NTSTATUS
SendTransport(PTEST_SOCKET Socket, PIRP Irp)
{
    ULONG Length = MmGetMdlByteCount(Irp->MdlAddress);

    if (Socket->Aborted)
        return CompleteTransport(Irp, STATUS_INVALID_CONNECTION, 0);
    if (Socket->SendStatus)
        return CompleteTransport(Irp, Socket->SendStatus, 0);
    Socket->Sent = realloc(Socket->Sent, Socket->SentLength + Length);
    RtlCopyMemory(Socket->Sent + Socket->SentLength, MmGetMdlVirtualAddress(Irp->MdlAddress), Length);
    Socket->SentLength += Length;
    if (((PTDI_REQUEST_KERNEL_SEND)&IoGetCurrentIrpStackLocation(Irp)->Parameters)->SendFlags & TDI_SEND_EXPEDITED)
        Socket->UrgentSends++;
    if (Socket->HoldSends)
        return Hold(&Socket->Send, Irp);

    /* However many sends follow each other, the stack does not grow with them */
    HOST_CHECK(!Socket->Sending);
    Socket->Sending = TRUE;
    CompleteTransport(Irp, STATUS_SUCCESS, Length);
    Socket->Sending = FALSE;
    return STATUS_SUCCESS;
}

/* Its request is pending in any case, but it is done before the call returns */
static NTSTATUS
SendDatagramTransport(PTEST_SOCKET Socket, PIRP Irp)
{
    PTDI_REQUEST_KERNEL_SENDDG Request = (PTDI_REQUEST_KERNEL_SENDDG)&IoGetCurrentIrpStackLocation(Irp)->Parameters;
    PTDI_CONNECTION_INFORMATION To = Request->SendDatagramInformation;
    PTA_IP_ADDRESS Address = To->RemoteAddress;
    ULONG Length = Request->SendLength;

    HOST_CHECK(!(Socket->Fcb->PollState & AFD_EVENT_SEND));
    HOST_CHECK(!Length || Length <= MmGetMdlByteCount(Irp->MdlAddress));
    HOST_CHECK(To->RemoteAddressLength >= (LONG)sizeof(*Address) && Address->TAAddressCount == 1);
    HOST_CHECK(Address->Address[0].AddressType == TDI_ADDRESS_TYPE_IP && Address->Address[0].AddressLength == TDI_ADDRESS_LENGTH_IP);
    HOST_CHECK(To->OptionsLength >= 0 && To->OptionsLength <= (LONG)sizeof(Socket->SentControl));
    IoMarkIrpPending(Irp);
    if (Socket->SendStatus)
    {
        CompleteTransport(Irp, Socket->SendStatus, 0);
        return STATUS_PENDING;
    }
    Socket->Datagrams++;
    Socket->SentPort = Address->Address[0].Address[0].sin_port;
    Socket->SentControlLength = To->OptionsLength;
    if (To->OptionsLength)
        RtlCopyMemory(Socket->SentControl, To->Options, To->OptionsLength);
    Socket->Sent = realloc(Socket->Sent, Length + 1);
    Socket->SentLength = Length;
    if (Length)
        RtlCopyMemory(Socket->Sent, MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority), Length);
    CompleteTransport(Irp, STATUS_SUCCESS, Length);
    return STATUS_PENDING;
}

ULONG
MakeAddress(PTRANSPORT_ADDRESS Address, USHORT Type, USHORT Number, BOOLEAN Local)
{
    ULONG Length = TaLengthOfTransportAddressByType(Type), Index;

    Address->TAAddressCount = 1;
    Address->Address[0].AddressType = Type;
    Address->Address[0].AddressLength = (USHORT)(Length - FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address));
    for (Index = 0; Index < Address->Address[0].AddressLength; Index++)
        Address->Address[0].Address[Index] = (UCHAR)(Number + Index * 3 + (Local ? 0x80 : 0));
    return Length;
}

/* A connection that is not one of a listener has nothing to tell */
static NTSTATUS
AnswerQuestion(PTEST_SOCKET Connection, PIRP Irp, PIO_STACK_LOCATION Stack)
{
    PTDI_ADDRESS_INFO Info;
    PMDL Mdl = Irp->MdlAddress;
    NTSTATUS Status = AddressStatus;
    ULONG Length;

    HOST_CHECK(((PTDI_REQUEST_KERNEL_QUERY_INFORMATION)&Stack->Parameters)->QueryType == TDI_QUERY_ADDRESS_INFO);
    HOST_CHECK(Connection->Connected && !Connection->Closed && Mdl != NULL);
    AddressQuestions++;
    if (!Status)
    {
        Length = FIELD_OFFSET(TDI_ADDRESS_INFO, Address) + TaLengthOfTransportAddressByType(Connection->AddressType);
        Info = MmGetMdlVirtualAddress(Mdl);
        if (MmGetMdlByteCount(Mdl) < Length)
            Status = STATUS_BUFFER_TOO_SMALL;
        else
            MakeAddress(&Info->Address, Connection->AddressType, 0, TRUE);
        if (!Status && WrongAddressLength)
            Info->Address.Address[0].AddressLength = WrongAddressLength;
    }
    Irp->MdlAddress = NULL;
    IoFreeMdl(Mdl);
    return Status;
}

/* These are requests that the driver waits for */
static NTSTATUS
ConnectionRequest(PTEST_SOCKET Connection, PIRP Irp, PIO_STACK_LOCATION Stack)
{
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(!Connection->Closed);
    if (Stack->MinorFunction == TDI_ASSOCIATE_ADDRESS)
    {
        HOST_CHECK(!Connection->Associated);
        Connection->Listener = SocketOfTransport(((PTDI_REQUEST_KERNEL_ASSOCIATE)&Stack->Parameters)->AddressHandle);
        Status = AssociateStatus;
        Connection->Associated = NT_SUCCESS(Status);
    }
    else if (Stack->MinorFunction == TDI_DISASSOCIATE_ADDRESS)
        Connection->Associated = FALSE;
    else
        Status = AnswerQuestion(Connection, Irp, Stack);
    CompleteTransport(Irp, Status, 0);
    IoFreeIrp(Irp);
    return Status;
}

static NTSTATUS
StartListen(PTEST_SOCKET Connection, PIRP Irp, PIO_STACK_LOCATION Stack)
{
    HOST_CHECK(Connection->Associated && !Connection->Connected && !Connection->Closed);
    Connection->Caller = ((PTDI_REQUEST_KERNEL_LISTEN)&Stack->Parameters)->ReturnConnectionInformation;
    Connection->AddressType = ((PTRANSPORT_ADDRESS)Connection->Caller->RemoteAddress)->Address[0].AddressType;
    if (ListenStatus)
        return CompleteTransport(Irp, ListenStatus, 0);
    return Hold(&Connection->Listen, Irp);
}

static NTSTATUS
StartConnect(PTEST_SOCKET Connection, PIRP Irp, PIO_STACK_LOCATION Stack)
{
    PTDI_REQUEST_KERNEL Request = (PTDI_REQUEST_KERNEL)&Stack->Parameters;

    HOST_CHECK(Connection->Associated && !Connection->Connected && !Connection->Closed && !Connection->Aborted);
    Connection->Call = Request->RequestConnectionInformation;
    Connection->Return = Request->ReturnConnectionInformation;
    Connection->Connecting = Irp;
    if (ConnectStatus == STATUS_PENDING)
    {
        Connection->Connecting = NULL;
        return Hold(&Connection->Connecting, Irp);
    }
    AnswerConnect(Connection, ConnectStatus);
    return ConnectStatus;
}

PTEST_SOCKET
Attempt(PTEST_SOCKET Socket)
{
    PTEST_SOCKET Connection, Found = NULL;
    PLIST_ENTRY Entry;

    for (Entry = Connections.Flink; Entry != &Connections; Entry = Entry->Flink)
    {
        Connection = CONTAINING_RECORD(Entry, TEST_SOCKET, Link);
        if (Connection->Listener != Socket || (!Connection->Connecting && !Connection->Connected))
            continue;
        HOST_CHECK(!Found);
        Found = Connection;
    }
    return Found;
}

NETIO_STATUS NETIOAPI_API_
GetBestRoute2(NET_LUID *Luid, NET_IFINDEX Index, const SOCKADDR_INET *Source, const SOCKADDR_INET *Destination, ULONG Options,
              PMIB_IPFORWARD_ROW2 Route, SOCKADDR_INET *Best)
{
    *Best = RouteSource;
    return RouteStatus;
}

static PTEST_SOCKET
ListeningConnection(PTEST_SOCKET Listener)
{
    PTEST_SOCKET Connection = NULL, Found = NULL;
    PLIST_ENTRY Entry;

    for (Entry = Connections.Flink; Entry != &Connections; Entry = Entry->Flink)
    {
        Connection = CONTAINING_RECORD(Entry, TEST_SOCKET, Link);
        if (Connection->Listener == Listener && Connection->Listen)
        {
            HOST_CHECK(!Found);
            Found = Connection;
        }
    }
    return Found;
}

PTEST_SOCKET
Connect(PTEST_SOCKET Listener, USHORT Number)
{
    PTEST_SOCKET Connection = ListeningConnection(Listener);
    PTRANSPORT_ADDRESS Address;
    PIRP Irp;

    if (!Connection)
        HostFail("nobody listens");
    Address = Connection->Caller->RemoteAddress;
    HOST_CHECK(MakeAddress(Address, Connection->AddressType, Number, FALSE) == (ULONG)Connection->Caller->RemoteAddressLength);
    Connection->Connected = TRUE;
    Irp = Connection->Listen;
    Connection->Listen = NULL;
    CompleteTransport(Irp, STATUS_SUCCESS, 0);
    return Connection;
}

VOID
FailListen(PTEST_SOCKET Listener, NTSTATUS Status)
{
    PTEST_SOCKET Connection = ListeningConnection(Listener);
    PIRP Irp = Connection->Listen;

    Connection->Listen = NULL;
    CompleteTransport(Irp, Status, 0);
}

VOID
ForgetConnections(VOID)
{
    PTEST_SOCKET Connection;

    HOST_CHECK_MSG(OpenConnections == 0, "%u connections are open", OpenConnections);
    while (!IsListEmpty(&Connections))
    {
        Connection = CONTAINING_RECORD(RemoveHeadList(&Connections), TEST_SOCKET, Link);
        if (Connection->Listen || Connection->Waiting || Connection->Connecting)
            HostFail("the transport still works for a connection");
        free(Connection->Sent);
        free(Connection->Queue);
        free(Connection);
    }
    OpenConnections = 0;
}

static NTSTATUS NTAPI
DispatchTransport(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTEST_SOCKET Socket = SocketOfTransport(Stack->FileObject);
    PTDI_REQUEST_KERNEL_RECEIVE Request = (PTDI_REQUEST_KERNEL_RECEIVE)&Stack->Parameters;
    NTSTATUS Status;
    ULONG Count = 0;

    if (Stack->MinorFunction == TDI_ASSOCIATE_ADDRESS || Stack->MinorFunction == TDI_DISASSOCIATE_ADDRESS ||
        Stack->MinorFunction == TDI_QUERY_INFORMATION)
        return ConnectionRequest(Socket, Irp, Stack);
    if (Stack->MinorFunction == TDI_LISTEN)
        return StartListen(Socket, Irp, Stack);
    if (Stack->MinorFunction == TDI_CONNECT)
        return StartConnect(Socket, Irp, Stack);
    if (Stack->MinorFunction == TDI_DISCONNECT)
        return DisconnectTransport(Socket, Irp);
    if (Stack->MinorFunction == TDI_SEND)
        return SendTransport(Socket, Irp);
    if (Stack->MinorFunction == TDI_SEND_DATAGRAM)
        return SendDatagramTransport(Socket, Irp);
    if (Stack->MinorFunction != TDI_RECEIVE && Stack->MinorFunction != TDI_RECEIVE_DATAGRAM)
        return CompleteTransport(Irp, STATUS_NOT_SUPPORTED, 0);

    /* The driver has one receive at a time, and none that writes nothing */
    HOST_CHECK(!Socket->Waiting && !Socket->Aborted);
    if (Stack->MinorFunction == TDI_RECEIVE)
    {
        HOST_CHECK(Request->ReceiveLength != 0);
        if (Request->ReceiveFlags & TDI_RECEIVE_PEEK)
            Socket->Peeks++;
        else
            Socket->Receives++;
        Socket->LongestReceive = max(Socket->LongestReceive, Request->ReceiveLength);
        if (Socket->Refuse)
        {
            Status = Socket->Refuse;
            Socket->Refuse = STATUS_SUCCESS;
            return CompleteTransport(Irp, Status, 0);
        }
        Status = ReadQueue(Socket, Irp, &Count);
        if (Status != STATUS_PENDING)
            return CompleteTransport(Irp, Status, Count);
    }
    else
    {
        Socket->Receives++;
    }
    IoMarkIrpPending(Irp);
    Socket->Waiting = Irp;
    IoSetCancelRoutine(Irp, CancelTransport);
    return STATUS_PENDING;
}

VOID
Arrive(PTEST_SOCKET Socket, const VOID *Data, ULONG Length)
{
    if (Socket->Head == Socket->Tail && !Socket->MarkCount)
        Socket->Head = Socket->Tail = 0;
    if (Length > QUEUE_SIZE - Socket->Tail)
        HostFail("the test sends more than its transport can hold");
    RtlCopyMemory(Socket->Queue + Socket->Tail, Data, Length);
    Socket->Tail += Length;
    GiveToWaiting(Socket);
}

VOID
ArriveUrgent(PTEST_SOCKET Socket, CHAR Byte)
{
    if (Socket->Head == Socket->Tail && !Socket->MarkCount)
        Socket->Head = Socket->Tail = 0;
    if (Socket->MarkCount == MOST_MARKS)
        HostFail("the test sends more urgent bytes than its transport can hold");
    Socket->Marks[Socket->MarkCount++] = Socket->Tail;
    Arrive(Socket, &Byte, 1);
}

VOID
SetAddress(PTA_IP_ADDRESS Address, USHORT Port)
{
    RtlZeroMemory(Address, sizeof(*Address));
    Address->TAAddressCount = 1;
    Address->Address[0].AddressLength = TDI_ADDRESS_LENGTH_IP;
    Address->Address[0].AddressType = TDI_ADDRESS_TYPE_IP;
    Address->Address[0].Address[0].in_addr = 0x0100007f;
    Address->Address[0].Address[0].sin_port = Port;
}

/* A datagram that finds no receive waiting is lost */
VOID
ArriveDatagram(PTEST_SOCKET Socket, NTSTATUS Status, USHORT Port, const VOID *Data, ULONG Length, const VOID *Control, ULONG ControlLength)
{
    PTDI_REQUEST_KERNEL_RECEIVEDG Request;
    PTDI_CONNECTION_INFORMATION From;

    HOST_CHECK(Socket->Waiting != NULL);
    if (!Socket->Waiting)
        return;
    Request = (PTDI_REQUEST_KERNEL_RECEIVEDG)&IoGetCurrentIrpStackLocation(Socket->Waiting)->Parameters;
    From = Request->ReturnDatagramInformation;
    HOST_CHECK(Request->ReceiveLength >= Length && From->OptionsLength >= (LONG)ControlLength);
    RtlCopyMemory(MmGetMdlVirtualAddress(Socket->Waiting->MdlAddress), Data, Length);
    if (ControlLength)
        RtlCopyMemory(From->Options, Control, ControlLength);
    From->OptionsLength = ControlLength;
    SetAddress(From->RemoteAddress, Port);
    CompleteWaiting(Socket, Status, Length);
}

VOID
End(PTEST_SOCKET Socket, NTSTATUS Status)
{
    Socket->Ended = TRUE;
    Socket->EndStatus = Status;
    GiveToWaiting(Socket);
}

static LIST_ENTRY OpenSockets = { &OpenSockets, &OpenSockets };

static VOID
CountReference(PVOID Object, LONG Change)
{
    PTEST_SOCKET Socket;
    PLIST_ENTRY Entry;

    __atomic_add_fetch(&HostObjectReferences, Change, __ATOMIC_SEQ_CST);
    for (Entry = OpenSockets.Flink; Entry != &OpenSockets; Entry = Entry->Flink)
    {
        Socket = CONTAINING_RECORD(Entry, TEST_SOCKET, Open);
        if (Object == &Socket->File)
            Socket->FileReferences += Change;
    }
}

LONG_PTR
ObfReferenceObject(PVOID Object)
{
    CountReference(Object, 1);
    return HostObjectReferences;
}

LONG_PTR
ObfDereferenceObject(PVOID Object)
{
    CountReference(Object, -1);
    return HostObjectReferences;
}

/* The program */
static PIO_STACK_LOCATION
Prepare(PCALL Call, PTEST_SOCKET Socket, UCHAR Major)
{
    PIO_STACK_LOCATION Stack;

    Call->Socket = Socket;
    Call->Irp = IoAllocateIrp(1, FALSE);
    Call->Irp->Cancel = CancelledBefore;
    Call->Irp->RequestorMode = CallerMode;
    Call->Irp->UserIosb = &Call->Io;
    Call->Io.Status = STATUS_PENDING;
    Call->Io.Information = 0;
    Stack = IoGetNextIrpStackLocation(Call->Irp);
    Stack->MajorFunction = Major;
    Stack->FileObject = &Socket->File;
    return Stack;
}

/* If the program has closed its handle, the last reference to the socket goes with the request, and it may do that while the driver
   begins with the request. A driver that still has the socket locked needs a reference of its own then */
static NTSTATUS NTAPI
EndCall(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PCALL Call = Context;
    PTEST_SOCKET Socket = Call->Socket;

    if ((Call->Submitting || Socket->CleanedUp) && Socket->Fcb && Socket->Fcb->Mutex.Header.SignalState != 1)
        HOST_CHECK_MSG(Socket->FileReferences > 0, "major %u, control %x: completed on a locked socket without a reference",
                       ((PIO_STACK_LOCATION)(Irp + 1))->MajorFunction,
                       ((PIO_STACK_LOCATION)(Irp + 1))->Parameters.DeviceIoControl.IoControlCode);
    return Call->OnCompletion ? Call->OnCompletion(DeviceObject, Irp, Socket) : STATUS_CONTINUE_COMPLETION;
}

/* A socket goes away with the last reference, which another request can have */
static VOID
Close(PTEST_SOCKET Socket)
{
    CALL Call;

    RemoveEntryList(&Socket->Open);
    Socket->Fcb = NULL;
    Submit(&Call, Socket, IRP_MJ_CLOSE, 0, 0);
    HOST_CHECK(Call.Io.Status == STATUS_SUCCESS);
    IoFreeIrp(Call.Irp);
    HOST_CHECK(!Socket->Waiting && !Socket->Send && !Socket->Disconnecting);
    HOST_CHECK(!HostQueuedWorkItems());
    free(Socket->Sent);
    free(Socket->Queue);
    free(Socket);
}

static VOID
CloseUnused(VOID)
{
    PLIST_ENTRY Entry, Next;
    PTEST_SOCKET Socket;

    for (Entry = OpenSockets.Flink; Entry != &OpenSockets; Entry = Next)
    {
        Next = Entry->Flink;
        Socket = CONTAINING_RECORD(Entry, TEST_SOCKET, Open);
        if (Socket->Closing && !Socket->FileReferences)
            Close(Socket);
    }
}

/* A packet is marked as pending exactly if the call says so; everything else is complete when the call returns */
static VOID
Issue(PCALL Call)
{
    PTEST_SOCKET Socket = Call->Socket;
    const LONG Before = Socket->Fcb ? Socket->Fcb->Mutex.Header.SignalState : 0;
    PIO_STACK_LOCATION Stack;

    IoSetCompletionRoutine(Call->Irp, EndCall, Call, TRUE, TRUE, TRUE);
    Call->OnCompletion = OnCompletion;
    OnCompletion = NULL;
    Call->Submitting = TRUE;
    Call->Returned = IoCallDriver(Afd, Call->Irp);
    Call->Submitting = FALSE;

    Stack = (PIO_STACK_LOCATION)(Call->Irp + 1);
    if (Call->Returned == STATUS_PENDING)
    {
        HOST_CHECK(Stack->Control & SL_PENDING_RETURNED);
    }
    else
    {
        HOST_CHECK(!(Stack->Control & SL_PENDING_RETURNED));
        HOST_CHECK(Call->Io.Status == Call->Returned);
    }
    HOST_CHECK(!Socket->Fcb || Socket->Fcb->Mutex.Header.SignalState == Before);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
}

VOID
SubmitBuffers(PCALL Call, PTEST_SOCKET Socket, ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    PIO_STACK_LOCATION Stack = Prepare(Call, Socket, IRP_MJ_DEVICE_CONTROL);

    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    Stack->Parameters.DeviceIoControl.Type3InputBuffer = Input;
    Call->Irp->UserBuffer = Output;
    Issue(Call);
}

VOID
Submit(PCALL Call, PTEST_SOCKET Socket, UCHAR Major, ULONG Code, ULONG Length)
{
    PIO_STACK_LOCATION Stack = Prepare(Call, Socket, Major);

    if (Major == IRP_MJ_DEVICE_CONTROL)
    {
        Stack->Parameters.DeviceIoControl.IoControlCode = Code;
        Stack->Parameters.DeviceIoControl.InputBufferLength = Length;
        Stack->Parameters.DeviceIoControl.OutputBufferLength = Length - MissingOutput;
        Stack->Parameters.DeviceIoControl.Type3InputBuffer = &Call->Request;
        Call->Irp->AssociatedIrp.SystemBuffer = Call->Irp->UserBuffer = &Call->Request;
    }
    else if (Major == IRP_MJ_WRITE)
    {
        Stack->Parameters.Write.Length = Length;
        Call->Irp->UserBuffer = Call->Buffers[0].buf;
    }
    else if (Major == IRP_MJ_READ)
    {
        Stack->Parameters.Read.Length = Length;
        Call->Irp->UserBuffer = Call->Buffers[0].buf;
    }
    Issue(Call);
}

PTEST_SOCKET
AcceptingSocket(PCALL Call, PVOID Buffer, ULONG Length, const CHAR *Early, PTEST_SOCKET *Connection)
{
    PTEST_SOCKET Listener = ListeningSocket(TDI_ADDRESS_TYPE_IP), Socket = NewSocket(0);
    AFD_SUPER_ACCEPT_INFO Info = { &Socket->File, Length, 0, REMOTE_ROOM };

    *Connection = Connect(Listener, 1);
    Arrive(*Connection, Early, (ULONG)strlen(Early));
    SubmitBuffers(Call, Listener, IOCTL_AFD_SUPER_ACCEPT, Buffer, Length + REMOTE_ROOM, &Info, sizeof(Info));
    HOST_CHECK(IsWaiting(Call) == !*Early);
    CloseSocket(Listener);
    HOST_CHECK(IsWaiting(Call) == !*Early);
    return Socket;
}

BOOLEAN
IsWaiting(PCALL Call)
{
    return Call->Io.Status == STATUS_PENDING;
}

NTSTATUS
Done(PCALL Call)
{
    if (IsWaiting(Call))
    {
        HOST_CHECK_MSG(FALSE, "a call has not come back");
        IoCancelIrp(Call->Irp);
    }
    if (IsWaiting(Call))
        HostFail("a call cannot be cancelled");
    HOST_CHECK(!Call->Irp->MdlAddress);
    IoFreeIrp(Call->Irp);
    Call->Irp = NULL;
    CloseUnused();
    return Call->Io.Status;
}

VOID
Cancel(PCALL Call)
{
    IoCancelIrp(Call->Irp);
}

static ULONG
PrepareReceive(PCALL Call, ULONG Count, ULONG AfdFlags, ULONG TdiFlags)
{
    PAFD_RECV_INFO Request = &Call->Request.Stream;

    Request->BufferArray = Call->Buffers;
    Request->BufferCount = Count;
    Request->AfdFlags = AfdFlags;
    Request->TdiFlags = TdiFlags;
    return sizeof(*Request);
}

VOID
ReceiveBuffers(PCALL Call, PTEST_SOCKET Socket, ULONG Count, ULONG AfdFlags, ULONG TdiFlags)
{
    Submit(Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_RECV, PrepareReceive(Call, Count, AfdFlags, TdiFlags));
}

VOID
Receive(PCALL Call, PTEST_SOCKET Socket, PVOID Buffer, ULONG Length, ULONG AfdFlags, ULONG TdiFlags)
{
    Call->Buffers[0].buf = Buffer;
    Call->Buffers[0].len = Length;
    ReceiveBuffers(Call, Socket, 1, AfdFlags, TdiFlags);
}

BOOLEAN
Fast(ULONG Code, BOOLEAN Wait, PCALL Call, PTEST_SOCKET Socket, ULONG Length)
{
    BOOLEAN Taken;

    Taken = AfdDriver.FastIoDispatch->FastIoDeviceControl(&Socket->File, Wait, &Call->Request, Length, NULL, 0, Code, &Call->Io, Afd);
    HOST_CHECK(Socket->Fcb->Mutex.Header.SignalState == 1);
    return Taken;
}

BOOLEAN
FastReceive(PCALL Call, PTEST_SOCKET Socket, ULONG Count, ULONG AfdFlags, ULONG TdiFlags)
{
    return Fast(IOCTL_AFD_RECV, TRUE, Call, Socket, PrepareReceive(Call, Count, AfdFlags, TdiFlags));
}

LONG
Get(PTEST_SOCKET Socket, PVOID Buffer, ULONG Length, ULONG TdiFlags)
{
    CALL Call;
    NTSTATUS Status;

    Receive(&Call, Socket, Buffer, Length, AFD_IMMEDIATE, TdiFlags);
    Status = Done(&Call);
    return NT_SUCCESS(Status) ? (LONG)Call.Io.Information : (LONG)Status;
}

VOID
Send(PCALL Call, PTEST_SOCKET Socket, const VOID *Data, ULONG Length, ULONG AfdFlags, ULONG TdiFlags)
{
    Call->Buffers[0] = (AFD_WSABUF){ Length, (PCHAR)Data };
    Call->Request.Send = (AFD_SEND_INFO){ Call->Buffers, 1, AfdFlags, TdiFlags };
    Submit(Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SEND, sizeof(Call->Request.Send));
}

NTSTATUS
SendByte(PTEST_SOCKET Socket)
{
    CALL Call;

    Send(&Call, Socket, "x", 1, 0, 0);
    return Done(&Call);
}

/* Takes the room that the window has, so that the next send has to wait, whatever its length */
ULONG
FillWindow(PTEST_SOCKET Socket)
{
    const ULONG Length = Socket->Fcb->Send.Size - Socket->Fcb->Send.BytesUsed;
    PVOID Data = malloc(Length);
    CALL Call;

    memset(Data, 'f', Length);
    Send(&Call, Socket, Data, Length, 0, 0);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == Length);
    free(Data);
    return Length;
}

BOOLEAN
SentIs(PTEST_SOCKET Socket, const CHAR *Expected)
{
    return Socket->SentLength == strlen(Expected) && !memcmp(Socket->Sent, Expected, Socket->SentLength);
}

ULONG
Unread(PTEST_SOCKET Socket)
{
    CALL Call;

    Call.Request.Info.InformationClass = AFD_INFO_RECEIVE_CONTENT_SIZE;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_GET_INFO, sizeof(Call.Request.Info));
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
    return Call.Request.Info.Information.Ulong;
}

VOID
SetSocket(PTEST_SOCKET Socket, ULONG Class, ULONG Value)
{
    CALL Call;

    RtlZeroMemory(&Call.Request.Info, sizeof(Call.Request.Info));
    Call.Request.Info.InformationClass = Class;
    Call.Request.Info.Information.Ulong = Value;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SET_INFO, sizeof(Call.Request.Info));
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
}

VOID
StartDisconnect(PCALL Call, PTEST_SOCKET Socket, ULONG Type, LONGLONG Timeout)
{
    Call->Request.Disconnect.DisconnectType = Type;
    Call->Request.Disconnect.Timeout.QuadPart = Timeout;
    Submit(Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_DISCONNECT, sizeof(Call->Request.Disconnect));
}

NTSTATUS
Disconnect(PTEST_SOCKET Socket, ULONG Type)
{
    CALL Call;

    StartDisconnect(&Call, Socket, Type, 0);
    return Done(&Call);
}

/* What a poll that does not wait finds */
ULONG
Events(PTEST_SOCKET Socket)
{
    PAFD_POLL_INFO Poll;
    CALL Call;

    Poll = &Call.Request.Poll;
    RtlZeroMemory(Poll, sizeof(*Poll));
    Poll->HandleCount = 1;
    Poll->Handles[0].Handle = (SOCKET)&Socket->File;
    Poll->Handles[0].Events = AFD_ALL_EVENTS;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, sizeof(*Poll));
    if (IsWaiting(&Call))
    {
        Cancel(&Call);
        Done(&Call);
        return 0;
    }
    HOST_CHECK(NT_SUCCESS(Done(&Call)));
    return Poll->HandleCount ? Poll->Handles[0].Events : 0;
}

VOID
SelectEvents(PTEST_SOCKET Socket, PKEVENT Event, ULONG Events)
{
    CALL Call;

    Call.Request.Select.EventObject = Event;
    Call.Request.Select.Events = Events;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_EVENT_SELECT, sizeof(Call.Request.Select));
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
}

ULONG
Enumerate(PTEST_SOCKET Socket, PKEVENT Event, PNTSTATUS CloseStatus)
{
    CALL Call;

    RtlZeroMemory(&Call.Request.Enumerate, sizeof(Call.Request.Enumerate));
    Call.Request.Enumerate.Event = Event;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ENUM_NETWORK_EVENTS, sizeof(Call.Request.Enumerate));
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
    if (CloseStatus)
        *CloseStatus = Call.Request.Enumerate.EventStatus[FD_CLOSE_BIT];
    return Call.Request.Enumerate.PollEvents;
}

PTEST_SOCKET
NewSocket(ULONG Flags)
{
    static const WCHAR Name[] = L"\\Device\\Test";
    PTEST_SOCKET Socket = calloc(1, sizeof(*Socket));
    UCHAR Space[256] = { 0 };
    PFILE_FULL_EA_INFORMATION Ea = (PFILE_FULL_EA_INFORMATION)Space;
    PAFD_CREATE_PACKET Packet;
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    InsertTailList(&OpenSockets, &Socket->Open);
    Socket->Queue = malloc(QUEUE_SIZE);
    Socket->File.DeviceObject = Afd;
    Socket->Transport.DeviceObject = TransportDevice;

    Ea->EaNameLength = AFD_PACKET_COMMAND_LENGTH;
    RtlCopyMemory(Ea->EaName, AfdCommand, sizeof(AfdCommand));
    Packet = (PAFD_CREATE_PACKET)(Ea->EaName + Ea->EaNameLength + 1);
    Packet->EndpointFlags = Flags;
    Packet->SizeOfTransportName = sizeof(Name) - sizeof(WCHAR);
    RtlCopyMemory(Packet->TransportName, Name, sizeof(Name));
    Ea->EaValueLength = FIELD_OFFSET(AFD_CREATE_PACKET, TransportName) + sizeof(Name);

    Irp = IoAllocateIrp(1, FALSE);
    Irp->AssociatedIrp.SystemBuffer = Ea;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_CREATE;
    Stack->FileObject = &Socket->File;
    HOST_CHECK(IoCallDriver(Afd, Irp) == STATUS_SUCCESS);
    IoFreeIrp(Irp);
    Socket->Fcb = Socket->File.FsContext;
    if (!Socket->Fcb)
        HostFail("no socket");
    return Socket;
}

LONG
Held(PTEST_SOCKET Socket)
{
    return HostObjectReferences - Socket->References;
}

static VOID
Bind(PTEST_SOCKET Socket, PTRANSPORT_ADDRESS Address, ULONG Length)
{
    union
    {
        AFD_BIND_DATA Bind;
        UCHAR Space[160];
    } Request = { 0 };
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    Request.Bind.ShareType = AFD_SHARE_WILDCARD;
    RtlCopyMemory(&Request.Bind.Address, Address, Length);
    Irp = IoAllocateIrp(1, FALSE);
    Irp->RequestorMode = KernelMode;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->FileObject = &Socket->File;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_AFD_BIND;
    Stack->Parameters.DeviceIoControl.InputBufferLength = FIELD_OFFSET(AFD_BIND_DATA, Address) + Length;
    Stack->Parameters.DeviceIoControl.Type3InputBuffer = &Request;
    Binding = Socket;
    HOST_CHECK(IoCallDriver(Afd, Irp) == STATUS_SUCCESS);
    Binding = NULL;
    IoFreeIrp(Irp);
}

/* Its connection has no file of its own, so everything the transport does for it is found in the socket */
PTEST_SOCKET
ConnectedSocket(ULONG Window)
{
    const NTSTATUS Answer = ConnectStatus;
    PTEST_SOCKET Socket = NewSocket(0);
    TA_IP_ADDRESS Address;
    union
    {
        AFD_CONNECT_INFO Info;
        UCHAR Space[64];
    } Request = { 0 };
    CALL Call;

    SetAddress(&Address, 1000);
    Bind(Socket, (PTRANSPORT_ADDRESS)&Address, sizeof(Address));
    if (Window)
        Socket->Fcb->Recv.Size = Window;
    SetAddress((PTA_IP_ADDRESS)&Request.Info.RemoteAddress, 80);
    Joining = Socket;
    ConnectStatus = STATUS_SUCCESS;
    SubmitBuffers(&Call, Socket, IOCTL_AFD_CONNECT, &Request, FIELD_OFFSET(AFD_CONNECT_INFO, RemoteAddress) + sizeof(Address), NULL, 0);
    ConnectStatus = Answer;
    Joining = NULL;
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
    Socket->Fcb->PollState &= ~AFD_EVENT_CONNECT;
    Socket->References = HostObjectReferences;
    return Socket;
}

PTEST_SOCKET
DatagramSocket(VOID)
{
    PTEST_SOCKET Socket = NewSocket(AFD_ENDPOINT_CONNECTIONLESS | AFD_ENDPOINT_MESSAGE_ORIENTED);
    TA_IP_ADDRESS Address;

    SetAddress(&Address, 1000);
    Bind(Socket, (PTRANSPORT_ADDRESS)&Address, sizeof(Address));
    HOST_CHECK(Socket->Waiting != NULL);
    return Socket;
}

PTEST_SOCKET
BoundSocket(USHORT Type)
{
    PTEST_SOCKET Socket = NewSocket(0);
    ULONG Space[40];
    ULONG Length = MakeAddress((PTRANSPORT_ADDRESS)Space, Type, 0, TRUE);

    Bind(Socket, (PTRANSPORT_ADDRESS)Space, Length);
    return Socket;
}

NTSTATUS
Listen(PTEST_SOCKET Socket)
{
    CALL Call;

    Call.Request.Listen = (AFD_LISTEN_DATA){ FALSE, 5, FALSE };
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_START_LISTEN, sizeof(Call.Request.Listen));
    return Done(&Call);
}

PTEST_SOCKET
ListeningSocket(USHORT Type)
{
    PTEST_SOCKET Socket = BoundSocket(Type);

    HOST_CHECK(Listen(Socket) == STATUS_SUCCESS);
    return Socket;
}

VOID
CleanUp(PTEST_SOCKET Socket)
{
    CALL Call;

    Submit(&Call, Socket, IRP_MJ_CLEANUP, 0, 0);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
    Socket->CleanedUp = TRUE;
}

/* The last reference to the file is gone, so nothing may still work for the socket in the background */
VOID
CloseSocket(PTEST_SOCKET Socket)
{
    if (!Socket->CleanedUp)
        CleanUp(Socket);
    HOST_CHECK(!Socket->Fcb->BackgroundDisconnect);
    Socket->Closing = TRUE;
    CloseUnused();
}

int
StartDriver(VOID)
{
    ULONG Index;

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        TransportDriver.MajorFunction[Index] = DispatchTransport;
    if (!NT_SUCCESS(IoCreateDevice(&TransportDriver, 0, NULL, FILE_DEVICE_NETWORK, 0, FALSE, &TransportDevice)) ||
        !NT_SUCCESS(DriverEntry(&AfdDriver, NULL)))
        HostFail("the driver does not start");
    Afd = AfdDriver.DeviceObject;
    return Afd != NULL;
}
