/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Communication ports: messages, their readers and a port that is disconnected
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filters/fltmgr/object.c"
#include "drivers/filters/fltmgr/port.c"
#include <hostrt.h>
#include <pthread.h>
#include <unistd.h>

#define NOT_COMPLETED ((NTSTATUS)0x12345678)

typedef struct _REQUEST
{
    PIRP Irp;
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Returned;
    struct
    {
        FILTER_MESSAGE_HEADER Header;
        CHAR Text[16];
    } Buffer;
} REQUEST, *PREQUEST;

FLTP_GLOBALS FltGlobals;

static OBJECT_TYPE ServerType, ClientType;
static FLT_FILTER Filter;
static PFLT_PORT ServerPort, ClientPort;
static PFLTP_SERVER_PORT ServerObject;
static FILE_OBJECT File;
static DEVICE_OBJECT Device;
static ULONG Connects, Disconnects, Notifies, Objects;

static VOID (*WhenWaiting)(VOID);
static VOID (*WhenMapped)(VOID);
static VOID (*WhenLocking)(VOID);
static LONG LockCountdown;
static __thread BOOLEAN OtherThread;
static volatile BOOLEAN OtherBlocked;

KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    VOID (*Hook)(VOID) = WhenLocking;
    KIRQL Irql;

    if (!OtherThread && Hook && --LockCountdown == 0)
    {
        WhenLocking = NULL;
        Hook();
    }
    Irql = KfRaiseIrql(DISPATCH_LEVEL);
    while (__atomic_exchange_n(SpinLock, 1, __ATOMIC_ACQUIRE))
        usleep(100);
    return Irql;
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;
    VOID (*Hook)(VOID) = WhenWaiting;
    ULONG Tries;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (OtherThread)
    {
        OtherBlocked = TRUE;
        for (Tries = 0; Tries < 200 && !__atomic_load_n(&Header->SignalState, __ATOMIC_ACQUIRE); Tries++)
            usleep(5000);
    }
    else if (Hook)
    {
        WhenWaiting = NULL;
        Hook();
    }
    return __atomic_load_n(&Header->SignalState, __ATOMIC_ACQUIRE) ? STATUS_SUCCESS : STATUS_TIMEOUT;
}

PVOID MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE Mode, MEMORY_CACHING_TYPE Cache, PVOID Address, ULONG BugCheck, ULONG Priority)
{
    VOID (*Hook)(VOID) = WhenMapped;

    Mdl->MappedSystemVa = MmGetMdlVirtualAddress(Mdl);
    Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    if (Hook && !OtherThread)
    {
        WhenMapped = NULL;
        Hook();
    }
    return Mdl->MappedSystemVa;
}

NTSTATUS NTAPI ObCreateObject(KPROCESSOR_MODE ProbeMode, POBJECT_TYPE Type, POBJECT_ATTRIBUTES Attributes, KPROCESSOR_MODE Mode,
                              PVOID ParseContext, ULONG Size, ULONG PagedCharge, ULONG NonPagedCharge, PVOID *Object)
{
    HOST_CHECK(Type == &ServerType || Type == &ClientType);
    Objects++;
    *Object = malloc(Size);
    memset(*Object, 0xCC, Size);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObInsertObject(PVOID Object, PACCESS_STATE Access, ACCESS_MASK Desired, ULONG Bias, PVOID *New, PHANDLE Handle)
{
    *Handle = Object;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObCloseHandle(HANDLE Handle, KPROCESSOR_MODE Mode)
{
    FltpCloseClientPort(NULL, Handle, 0, 1);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    FltpCloseServerPort(NULL, Handle, 0, 1);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByName(PUNICODE_STRING Name, ULONG Attributes, PACCESS_STATE Access, ACCESS_MASK Desired,
                                       POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID ParseContext, PVOID *Object)
{
    HOST_CHECK(Name->Length == 8 && !memcmp(Name->Buffer, L"\\Dog", 8) && Type == &ServerType);
    *Object = ServerObject;
    return STATUS_SUCCESS;
}

static NTSTATUS FLTAPI Connect(PFLT_PORT Port, PVOID ServerCookie, PVOID Context, ULONG Size, PVOID *Cookie)
{
    HOST_CHECK(ServerCookie == &Filter && Size == 4 && !memcmp(Context, "ctx", 4));
    ClientPort = Port;
    Connects++;
    *Cookie = &Connects;
    return STATUS_SUCCESS;
}

static VOID FLTAPI Disconnect(PVOID Cookie)
{
    HOST_CHECK(Cookie == &Connects);
    Disconnects++;
}

static NTSTATUS FLTAPI Notify(PVOID Cookie, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength, PULONG Returned)
{
    HOST_CHECK(Cookie == &Connects && InputLength == 3 && !memcmp(Input, "ask", 3) && OutputLength == 16);
    Notifies++;
    memcpy(Output, "told", 4);
    *Returned = 4;
    return STATUS_SUCCESS;
}

static VOID Prepare(PREQUEST Request, UCHAR Major)
{
    memset(Request, 0, sizeof(*Request));
    Request->IoStatus.Status = NOT_COMPLETED;
    Request->Irp = HostAllocateIrp(1);
    Request->Irp->UserIosb = &Request->IoStatus;
    Request->Stack = IoGetCurrentIrpStackLocation(Request->Irp);
    Request->Stack->MajorFunction = Major;
    Request->Stack->FileObject = &File;
}

/* A pended IRP is marked, and any other status is the one the IRP was completed with */
static VOID Deliver(PREQUEST Request)
{
    BOOLEAN Marked;

    Request->Returned = FltpMessageDispatch(&Device, Request->Irp);
    Marked = (Request->Stack->Control & SL_PENDING_RETURNED) != 0;
    if (Request->Returned == STATUS_PENDING)
        HOST_CHECK_MSG(Marked, "a pended IRP is not marked");
    else
        HOST_CHECK_MSG(!Marked && Request->IoStatus.Status == Request->Returned, "returned %#x, completed with %#x, marked %u",
                       Request->Returned, Request->IoStatus.Status, Marked);
}

static VOID Get(PREQUEST Request, ULONG Length)
{
    Prepare(Request, IRP_MJ_DEVICE_CONTROL);
    Request->Irp->UserBuffer = &Request->Buffer;
    Request->Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_FILTER_GET_MESSAGE;
    Request->Stack->Parameters.DeviceIoControl.OutputBufferLength = Length;
    Deliver(Request);
}

static BOOLEAN IsWaiting(PREQUEST Request)
{
    return Request->IoStatus.Status == NOT_COMPLETED;
}

static VOID Close(PREQUEST Request)
{
    if (Request->Irp->MdlAddress)
        IoFreeMdl(Request->Irp->MdlAddress);
    free(Request->Irp);
    Request->Irp = NULL;
}

static VOID Simple(UCHAR Major)
{
    REQUEST Request;

    Prepare(&Request, Major);
    Deliver(&Request);
    HOST_CHECK(Request.Returned == STATUS_SUCCESS);
    Close(&Request);
}

static VOID Open(VOID)
{
    static OBJECT_ATTRIBUTES Attributes = { .Length = sizeof(Attributes), .Attributes = OBJ_KERNEL_HANDLE };
    struct
    {
        FILE_FULL_EA_INFORMATION Ea;
        UCHAR Rest[64];
    } Input = { 0 };
    PFILTER_PORT_DATA Data = (PVOID)&Input.Ea.EaName[FLT_PORT_EA_NAME_LENGTH + 1];
    REQUEST Request;

    FltGlobals.ServerPortType = &ServerType;
    FltGlobals.ClientPortType = &ClientType;
    memset(&Filter, 0, sizeof(Filter));
    FltpInitializeObject(&Filter.Base, FLT_SIGNATURE_FILTER);
    InitializeListHead(&Filter.PortList);
    ExInitializeFastMutex(&Filter.PortLock);
    memset(&File, 0, sizeof(File));
    Connects = Disconnects = Notifies = 0;
    WhenWaiting = WhenMapped = WhenLocking = NULL;
    HOST_CHECK(FltCreateCommunicationPort(&Filter, &ServerPort, &Attributes, &Filter, Connect, Disconnect, Notify, 1) == STATUS_SUCCESS);
    ServerObject = (PVOID)ServerPort;

    Input.Ea.EaNameLength = FLT_PORT_EA_NAME_LENGTH;
    memcpy(Input.Ea.EaName, FLT_PORT_EA_NAME, FLT_PORT_EA_NAME_LENGTH);
    Input.Ea.EaValueLength = FIELD_OFFSET(FILTER_PORT_DATA, PortName) + 12;
    Data->PortNameLength = 8;
    Data->ContextSize = 4;
    memcpy(Data->PortName, L"\\Dog", 8);
    memcpy((PUCHAR)Data->PortName + 8, "ctx", 4);
    Prepare(&Request, IRP_MJ_CREATE);
    Request.Irp->AssociatedIrp.SystemBuffer = &Input;
    Request.Stack->Parameters.Create.EaLength = sizeof(Input);
    Deliver(&Request);
    HOST_CHECK(Request.Returned == STATUS_SUCCESS && Connects == 1 && File.FsContext2 == ClientPort && Filter.ClientPortCount == 1);
    Close(&Request);
}

static VOID Shut(VOID)
{
    PVOID Client = File.FsContext2;

    Simple(IRP_MJ_CLEANUP);
    Simple(IRP_MJ_CLOSE);
    FltCloseCommunicationPort(ServerPort);
    HOST_CHECK(File.FsContext2 == NULL && Filter.ClientPortCount == 0 && IsListEmpty(&Filter.PortList));
    HOST_CHECK(ServerObject->ConnectionCount == 0 && ServerObject->Closed && KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    free(Client);
    free(ServerObject);
}

static NTSTATUS SendText(PCSTR Text)
{
    LARGE_INTEGER Timeout = { .QuadPart = -10000 };

    return FltSendMessage(&Filter, &ClientPort, (PVOID)Text, (ULONG)strlen(Text), NULL, NULL, &Timeout);
}

static BOOLEAN Holds(PREQUEST Request, PCSTR Text)
{
    return Request->IoStatus.Status == STATUS_SUCCESS &&
           Request->IoStatus.Information == sizeof(FILTER_MESSAGE_HEADER) + strlen(Text) &&
           !memcmp(&Request->Buffer.Header + 1, Text, strlen(Text));
}

static REQUEST First, Second;

static VOID ReadSecond(VOID)
{
    Get(&Second, sizeof(Second.Buffer));
}

static VOID TestMessages(VOID)
{
    Open();
    Get(&First, sizeof(First.Buffer));
    HOST_CHECK(First.Returned == STATUS_PENDING && IsWaiting(&First));
    HOST_CHECK(SendText("one") == STATUS_SUCCESS);
    HOST_CHECK(Holds(&First, "one") && First.Buffer.Header.ReplyLength == 0 && First.Buffer.Header.MessageId == 1);
    Close(&First);

    HOST_CHECK(SendText("lost") == STATUS_TIMEOUT);

    WhenWaiting = ReadSecond;
    HOST_CHECK(SendText("two") == STATUS_SUCCESS);
    HOST_CHECK(Second.Returned == STATUS_PENDING && Holds(&Second, "two") && Second.Buffer.Header.MessageId == 3);
    Close(&Second);

    Get(&First, sizeof(FILTER_MESSAGE_HEADER) + 2);
    HOST_CHECK(SendText("big") == STATUS_TIMEOUT && First.IoStatus.Status == STATUS_BUFFER_TOO_SMALL);
    Close(&First);

    Get(&First, sizeof(FILTER_MESSAGE_HEADER) - 1);
    HOST_CHECK(First.Returned == STATUS_INVALID_PARAMETER);
    Close(&First);

    Get(&First, sizeof(First.Buffer));
    HOST_CHECK(IoCancelIrp(First.Irp) && First.IoStatus.Status == STATUS_CANCELLED);
    Close(&First);
    Shut();
}

static VOID Answer(VOID)
{
    struct
    {
        FILTER_REPLY_HEADER Header;
        CHAR Text[3];
    } Reply = { { STATUS_SUCCESS, First.Buffer.Header.MessageId }, "yes" };
    REQUEST Request;

    HOST_CHECK(Holds(&First, "ask") && First.Buffer.Header.ReplyLength == 8 + sizeof(FILTER_REPLY_HEADER));
    Prepare(&Request, IRP_MJ_DEVICE_CONTROL);
    Request.Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_FILTER_REPLY_MESSAGE;
    Request.Stack->Parameters.DeviceIoControl.Type3InputBuffer = &Reply;
    Request.Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(FILTER_REPLY_HEADER) + 3;
    Deliver(&Request);
    HOST_CHECK(Request.Returned == STATUS_SUCCESS);
    Close(&Request);
    Prepare(&Request, IRP_MJ_DEVICE_CONTROL);
    Request.Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_FILTER_REPLY_MESSAGE;
    Request.Stack->Parameters.DeviceIoControl.Type3InputBuffer = &Reply;
    Request.Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(FILTER_REPLY_HEADER) + 3;
    Deliver(&Request);
    HOST_CHECK(Request.Returned == STATUS_FLT_NO_WAITER_FOR_REPLY);
    Close(&Request);
}

static VOID TestReplyAndNotify(VOID)
{
    LARGE_INTEGER Timeout = { .QuadPart = -10000 };
    CHAR Reply[8] = "";
    ULONG Length = sizeof(Reply);
    REQUEST Request;

    Open();
    Get(&First, sizeof(First.Buffer));
    WhenWaiting = Answer;
    HOST_CHECK(FltSendMessage(&Filter, &ClientPort, "ask", 3, Reply, &Length, &Timeout) == STATUS_SUCCESS);
    HOST_CHECK(Length == 3 && !memcmp(Reply, "yes", 3));
    Close(&First);

    Prepare(&Request, IRP_MJ_DEVICE_CONTROL);
    Request.Irp->UserBuffer = &Request.Buffer;
    Request.Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_FILTER_SEND_MESSAGE;
    Request.Stack->Parameters.DeviceIoControl.Type3InputBuffer = "ask";
    Request.Stack->Parameters.DeviceIoControl.InputBufferLength = 3;
    Request.Stack->Parameters.DeviceIoControl.OutputBufferLength = 16;
    Deliver(&Request);
    HOST_CHECK(Request.Returned == STATUS_SUCCESS && Request.IoStatus.Information == 4 && Notifies == 1);
    Close(&Request);
    Shut();
}

static VOID CloseClient(VOID)
{
    FltCloseClientPort(&Filter, &ClientPort);
}

static VOID TestDisconnect(VOID)
{
    ULONG Allocated;

    Open();
    Get(&First, sizeof(First.Buffer));
    HOST_CHECK(First.Returned == STATUS_PENDING);
    CloseClient();
    HOST_CHECK(First.IoStatus.Status == STATUS_PORT_DISCONNECTED && ClientPort == NULL);
    Close(&First);

    Allocated = HostPoolAllocations;
    Get(&First, sizeof(First.Buffer));
    HOST_CHECK_MSG(First.Returned == STATUS_PORT_DISCONNECTED, "returned %#x", First.Returned);
    HOST_CHECK(First.IoStatus.Status == STATUS_PORT_DISCONNECTED && First.IoStatus.Information == 0);
    HOST_CHECK(HostPoolAllocations == Allocated);
    Close(&First);
    HOST_CHECK(SendText("late") == STATUS_PORT_DISCONNECTED);
    Shut();

    /* The filter closes the port between the reader's arrival and its place in the queue */
    Open();
    WhenLocking = CloseClient;
    LockCountdown = 1;
    Get(&First, sizeof(First.Buffer));
    HOST_CHECK(WhenLocking == NULL && First.IoStatus.Status == STATUS_PORT_DISCONNECTED);
    Close(&First);
    Shut();
}

static NTSTATUS OtherStatus;

static PVOID SendOther(PVOID Unused)
{
    OtherThread = TRUE;
    OtherStatus = SendText("two");
    return NULL;
}

static pthread_t Other;

static VOID StartOther(VOID)
{
    ULONG Tries;

    OtherBlocked = FALSE;
    HOST_CHECK(pthread_create(&Other, NULL, SendOther, NULL) == 0);
    for (Tries = 0; Tries < 400 && !OtherBlocked; Tries++)
        usleep(5000);
    HOST_CHECK(OtherBlocked);
}

static VOID TakeFirstMessage(VOID)
{
    Get(&Second, sizeof(Second.Buffer));
    HOST_CHECK(Holds(&Second, "one"));
    LockCountdown = 2;
    WhenLocking = StartOther;
}

/* One reader is taken out for a message that a second reader gets, and the next message arrives before the first is back */
static VOID TestMessageWhileReaderReturns(VOID)
{
    Open();
    Get(&First, sizeof(First.Buffer));
    WhenMapped = TakeFirstMessage;
    HOST_CHECK(SendText("one") == STATUS_SUCCESS);
    HOST_CHECK(WhenMapped == NULL && WhenLocking == NULL);
    pthread_join(Other, NULL);
    HOST_CHECK_MSG(OtherStatus == STATUS_SUCCESS, "the message ended with %#x", OtherStatus);
    HOST_CHECK(Holds(&First, "two"));
    if (IsWaiting(&First))
        IoCancelIrp(First.Irp);
    Close(&First);
    Close(&Second);
    Shut();
}

int main(void)
{
    TestMessages();
    TestReplyAndNotify();
    TestDisconnect();
    TestMessageWhileReaderReturns();
    return HOST_CHECK_DONE();
}
