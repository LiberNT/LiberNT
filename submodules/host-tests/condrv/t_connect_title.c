/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The title of a console's first connection is queued before any request of a later connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/base/condrv/condrv.c"
#include <hostrt.h>
#include <ucontext.h>

#define MARKER 0x4d41524b
#define TITLE_ALLOCATION 2

typedef struct _CLIENT
{
    ULONGLONG Process;
    FILE_OBJECT File;
    union
    {
        FILE_FULL_EA_INFORMATION Ea;
        UCHAR Buffer[sizeof(FILE_FULL_EA_INFORMATION) + sizeof(CONDRV_CONNECT_EA_NAME) + sizeof(CONDRV_CONNECT_MESSAGE)];
    } Message;
} CLIENT, *PCLIENT;

static CLIENT First, Second;
static FILE_OBJECT ServerFileObject, ConsoleFileObject;
static CD_FILE ConsoleFile;
static PCD_SERVER Server;
static PEPROCESS CurrentProcess;
static VOID (*OnAcquire)(VOID);
static VOID (*OnRelease)(VOID);
static VOID (*OnWait)(VOID);
static NTSTATUS SecondStatus;
static LONG FailAllocation = -1;
static ULONG Attached;

KIRQL ExAcquireSpinLockExclusive(PEX_SPIN_LOCK SpinLock)
{
    VOID (*Hook)(VOID) = OnAcquire;

    OnAcquire = NULL;
    if (Hook)
        Hook();
    HOST_CHECK_MSG(*SpinLock == 0, "the lock was taken while held");
    *SpinLock = 1;
    return KfRaiseIrql(DISPATCH_LEVEL);
}

VOID ExReleaseSpinLockExclusive(PEX_SPIN_LOCK SpinLock, KIRQL OldIrql)
{
    VOID (*Hook)(VOID) = OnRelease;

    *SpinLock = 0;
    KeLowerIrql(OldIrql);
    OnRelease = NULL;
    if (Hook)
        Hook();
}

KIRQL ExAcquireSpinLockShared(PEX_SPIN_LOCK SpinLock)
{
    return ExAcquireSpinLockExclusive(SpinLock);
}

VOID ExReleaseSpinLockShared(PEX_SPIN_LOCK SpinLock, KIRQL OldIrql)
{
    *SpinLock = 0;
    KeLowerIrql(OldIrql);
}

PEPROCESS NTAPI PsGetCurrentProcess(VOID)
{
    return CurrentProcess;
}

/* A console host answers at once that a process attached */
static VOID AnswerAttached(VOID)
{
    PLIST_ENTRY Entry, Next;

    for (Entry = Server->Queue.Flink; Entry != &Server->Queue; Entry = Next)
    {
        PCD_REQUEST Request = CONTAINING_RECORD(Entry, CD_REQUEST, Entry);

        Next = Entry->Flink;
        if (Request->Code != IOCTL_CONDRV_PROCESS_ATTACHED)
            continue;
        HOST_CHECK(Server->Legacy);
        RemoveEntryList(Entry);
        Attached++;
        CdFinishFastRequest(Request, STATUS_SUCCESS, 0);
    }
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    VOID (*Hook)(VOID) = OnWait;

    OnWait = NULL;
    if (Hook)
        Hook();
    AnswerAttached();
    if (!((PKEVENT)Object)->Header.SignalState)
        HostFail("a connection waits for a server that never answers");
    return STATUS_SUCCESS;
}

static NTSTATUS Create(PCLIENT Client, PCWSTR Title)
{
    static ACCESS_STATE AccessState;
    static IO_SECURITY_CONTEXT Security = { NULL, &AccessState, 0, 0 };
    PFILE_FULL_EA_INFORMATION Ea = &Client->Message.Ea;
    PEPROCESS Previous = CurrentProcess;
    PCONDRV_CONNECT_MESSAGE Message;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp = HostAllocateIrp(1);

    Stack = IoGetCurrentIrpStackLocation(Irp);
    RtlZeroMemory(&Client->File, sizeof(Client->File));
    Client->File.RelatedFileObject = &ConsoleFileObject;
    RtlInitUnicodeString(&Client->File.FileName, L"Connection");
    Stack->FileObject = &Client->File;
    Stack->Parameters.Create.SecurityContext = &Security;
    if (Title)
    {
        Ea->NextEntryOffset = 0;
        Ea->EaNameLength = sizeof(CONDRV_CONNECT_EA_NAME) - 1;
        Ea->EaValueLength = sizeof(CONDRV_CONNECT_MESSAGE);
        RtlCopyMemory(Ea->EaName, CONDRV_CONNECT_EA_NAME, sizeof(CONDRV_CONNECT_EA_NAME));
        Message = (PCONDRV_CONNECT_MESSAGE)(Ea->EaName + sizeof(CONDRV_CONNECT_EA_NAME));
        RtlZeroMemory(Message, sizeof(*Message));
        Message->TitleLength = (USHORT)(wcslen(Title) * sizeof(WCHAR));
        RtlCopyMemory(Message->Title, Title, Message->TitleLength);
        Irp->AssociatedIrp.SystemBuffer = Ea;
        Stack->Parameters.Create.EaLength = sizeof(Client->Message);
    }
    CurrentProcess = (PEPROCESS)&Client->Process;
    HostPoolFailAfter = FailAllocation;
    FailAllocation = -1;
    Status = CdDispatchCreate(NULL, Irp);
    CurrentProcess = Previous;
    return Status;
}

static VOID Start(BOOLEAN Legacy)
{
    ULONG i;

    CdLock = 0;
    InitializeListHead(&CdProcessList);
    for (i = 0; i < CD_PROCESS_BUCKETS; i++)
        InitializeListHead(&CdProcessHash[i]);
    Server = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Server), CD_TAG);
    RtlZeroMemory(Server, sizeof(*Server));
    InitializeListHead(&Server->Queue);
    InitializeListHead(&Server->ReadQueue);
    InitializeListHead(&Server->ReadIoIrps);
    InitializeListHead(&Server->Pending);
    InitializeListHead(&Server->Titles);
    Server->FileObject = &ServerFileObject;
    Server->Legacy = Legacy;
    RtlZeroMemory(&ConsoleFile, sizeof(ConsoleFile));
    ConsoleFile.Type = CdFileConsole;
    ConsoleFile.Console = CdCreateConsole(Server);
    HOST_CHECK(ConsoleFile.Console != NULL);
    ConsoleFileObject.FsContext = &ConsoleFile;
    SecondStatus = STATUS_PENDING;
    Attached = 0;
}

static VOID QueueMarker(VOID)
{
    PCD_REQUEST Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request), CD_TAG);

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Code = MARKER;
    InsertTailList(&Server->Queue, &Request->Entry);
}

static VOID AttachSecond(VOID)
{
    SecondStatus = Create(&Second, L"second");
    QueueMarker();
}

static VOID StartLegacy(VOID)
{
    CdStartLegacyServer(Server);
    QueueMarker();
}

static VOID FailRequest(VOID)
{
    HostPoolFailAfter = 0;
}

static VOID StartLegacyFailRequest(VOID)
{
    StartLegacy();
    FailRequest();
}

static VOID RecoverStartLegacy(VOID)
{
    HostPoolFailAfter = -1;
    StartLegacy();
}

static VOID FailRequestStartLegacy(VOID)
{
    FailRequest();
    OnAcquire = RecoverStartLegacy;
}

static VOID StartWindows(VOID)
{
    PCD_REQUEST Request = CONTAINING_RECORD(Server->Queue.Flink, CD_REQUEST, Entry);
    IO_STACK_LOCATION Stack = { 0 };
    DEVICE_OBJECT Device;

    Stack.FileObject = &ServerFileObject;
    Stack.DeviceObject = &Device;
    HOST_CHECK(CdWinStartServer(Server, &Stack, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Request->Code == CD_IO_CONNECT);
    RemoveEntryList(&Request->Entry);
    CdFinishFastRequest(Request, STATUS_SUCCESS, 0);
}

static VOID AcceptWindows(VOID)
{
    PCD_REQUEST Request = CONTAINING_RECORD(Server->Queue.Flink, CD_REQUEST, Entry);

    HOST_CHECK(Request->Code == CD_IO_CONNECT);
    RemoveEntryList(&Request->Entry);
    CdFinishFastRequest(Request, STATUS_SUCCESS, 0);
}

static VOID RefuseFirst(VOID)
{
    PCD_REQUEST Request = CONTAINING_RECORD(Server->Queue.Flink, CD_REQUEST, Entry);

    HOST_CHECK(Request->Code == CD_IO_CONNECT);
    RemoveEntryList(&Request->Entry);
    CdFinishFastRequest(Request, STATUS_ACCESS_DENIED, 0);
}

static ucontext_t MainContext, FirstContext;
static NTSTATUS FirstStatus;
static UCHAR FirstStack[256 * 1024];

static VOID LeaveFirst(VOID)
{
    swapcontext(&FirstContext, &MainContext);
}

static void RunFirst(void)
{
    OnWait = LeaveFirst;
    FirstStatus = Create(&First, L"first");
}

static VOID StartFirst(VOID)
{
    PEPROCESS Previous = CurrentProcess;

    FirstStatus = STATUS_PENDING;
    getcontext(&FirstContext);
    FirstContext.uc_stack.ss_sp = FirstStack;
    FirstContext.uc_stack.ss_size = sizeof(FirstStack);
    FirstContext.uc_link = &MainContext;
    makecontext(&FirstContext, RunFirst, 0);
    swapcontext(&MainContext, &FirstContext);
    CurrentProcess = Previous;
    HOST_CHECK(FirstStatus == STATUS_PENDING);
}

static VOID ResumeFirst(VOID)
{
    PEPROCESS Previous = CurrentProcess;

    swapcontext(&MainContext, &FirstContext);
    CurrentProcess = Previous;
    HOST_CHECK(FirstStatus != STATUS_PENDING);
}

static VOID RefuseFirstStartLegacy(VOID)
{
    RefuseFirst();
    ResumeFirst();
    StartLegacy();
}

static VOID RefuseFirstStartWindows(VOID)
{
    RefuseFirst();
    ResumeFirst();
    StartWindows();
}

static VOID RefuseBoth(VOID)
{
    RefuseFirst();
    ResumeFirst();
    RefuseFirst();
}

static VOID RefuseSecond(VOID)
{
    PCD_REQUEST Request = CONTAINING_RECORD(Server->Queue.Blink, CD_REQUEST, Entry);

    HOST_CHECK(Request->Code == CD_IO_CONNECT);
    HOST_CHECK(Server->Queue.Flink != Server->Queue.Blink);
    RemoveEntryList(&Request->Entry);
    CdFinishFastRequest(Request, STATUS_ACCESS_DENIED, 0);
}

static VOID Disconnect(VOID)
{
    CD_DEFERRED Deferred;

    CdInitDeferred(&Deferred);
    CdDisconnectServer(Server, &Deferred);
}

static BOOLEAN TakeTitle(PCWSTR Title)
{
    PCD_REQUEST Request;
    BOOLEAN Match;

    if (IsListEmpty(&Server->Queue))
        return FALSE;
    Request = CONTAINING_RECORD(Server->Queue.Flink, CD_REQUEST, Entry);
    if (Request->Code != IOCTL_CONDRV_INIT_TITLE)
        return FALSE;
    Match = Request->InSize == wcslen(Title) * sizeof(WCHAR) && RtlEqualMemory(Request->InData, Title, Request->InSize);
    RemoveEntryList(&Request->Entry);
    CdFreeRequest(Request);
    return Match;
}

static BOOLEAN TakeMarker(VOID)
{
    PCD_REQUEST Request;

    if (IsListEmpty(&Server->Queue))
        return FALSE;
    Request = CONTAINING_RECORD(Server->Queue.Flink, CD_REQUEST, Entry);
    if (Request->Code != MARKER)
        return FALSE;
    RemoveEntryList(&Request->Entry);
    CdFreeRequest(Request);
    return TRUE;
}

static VOID Finish(PCSTR Case)
{
    PCLIENT Clients[] = { &First, &Second };
    CD_DEFERRED Deferred;
    ULONG i;

    CdInitDeferred(&Deferred);
    Disconnect();
    for (i = 0; i < ARRAYSIZE(Clients); i++)
    {
        PCD_FILE File = Clients[i]->File.FsContext;

        if (!File)
            continue;
        CdReleaseFile(&Clients[i]->File, File, &Deferred);
        CdFreeFile(File);
        Clients[i]->File.FsContext = NULL;
    }
    CdDereferenceConsole(ConsoleFile.Console, &Deferred);
    while (!IsListEmpty(&Deferred.Processes))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Deferred.Processes), CD_DEFERRED_PROCESS, Entry), CD_TAG);
    if (Server->WorkItem)
        IoFreeWorkItem(Server->WorkItem);
    ExFreePoolWithTag(Server, CD_TAG);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%s: %u allocations, %u frees", Case, HostPoolAllocations, HostPoolFrees);
}

static VOID StartLegacyOnly(VOID)
{
    CdStartLegacyServer(Server);
}

static VOID TestEachAllocation(BOOLEAN Legacy)
{
    NTSTATUS Status;
    BOOLEAN Failed;
    LONG i = 0;

    do
    {
        Start(Legacy);
        OnWait = Legacy ? NULL : StartLegacyOnly;
        FailAllocation = i;
        Status = Create(&First, L"first");
        Failed = HostPoolFailAfter == -1;
        HostPoolFailAfter = -1;
        if (NT_SUCCESS(Status))
        {
            HOST_CHECK_MSG(TakeTitle(L"first"), "legacy %u, allocation %d: a connection succeeded without its title", Legacy, i);
        }
        else
        {
            HOST_CHECK(Failed && Status == STATUS_NO_MEMORY);
            HOST_CHECK(IsListEmpty(&Server->Queue));
            OnWait = Legacy ? NULL : StartLegacyOnly;
            HOST_CHECK(Create(&Second, L"second") == STATUS_SUCCESS);
            HOST_CHECK_MSG(TakeTitle(L"second"), "legacy %u, allocation %d: the next connection gave no title", Legacy, i);
        }
        HOST_CHECK(OnWait == NULL);
        HOST_CHECK(IsListEmpty(&Server->Queue));
        Finish("each allocation");
        i++;
    } while (Failed);
    HOST_CHECK_MSG(i > 3, "legacy %u: only %d allocations were tried", Legacy, i);
}

static VOID TestUnneededTitle(BOOLEAN Windows)
{
    Start(!Windows);
    OnWait = Windows ? StartWindows : NULL;
    HOST_CHECK(Create(&First, L"first") == STATUS_SUCCESS);
    HOST_CHECK(Windows || TakeTitle(L"first"));
    HOST_CHECK(IsListEmpty(&Server->Queue));
    OnWait = Windows ? AcceptWindows : NULL;
    FailAllocation = TITLE_ALLOCATION;
    HOST_CHECK_MSG(Create(&Second, L"second") == STATUS_SUCCESS, "Windows %u: a later connection needed a title", Windows);
    HOST_CHECK(HostPoolFailAfter == -1);
    HOST_CHECK(OnWait == NULL);
    HOST_CHECK(IsListEmpty(&Server->Queue));
    HOST_CHECK_MSG(Attached == (Windows ? 0 : 2), "Windows %u: the console host heard of %u processes", Windows, Attached);
    Finish("title of a later connection");
}

static VOID TestFirstOnWindows(VOID)
{
    Start(FALSE);
    Server->Windows = TRUE;
    OnWait = AcceptWindows;
    FailAllocation = TITLE_ALLOCATION;
    HOST_CHECK_MSG(Create(&First, L"first") == STATUS_SUCCESS, "a server of the Windows protocol needed a title");
    HOST_CHECK(HostPoolFailAfter == -1);
    HOST_CHECK(OnWait == NULL);
    HOST_CHECK(IsListEmpty(&Server->Queue));
    Finish("first connection to a server of the Windows protocol");
}

static VOID TestTwoWaiting(VOID)
{
    Start(FALSE);
    StartFirst();
    OnWait = RefuseFirstStartLegacy;
    HOST_CHECK(Create(&Second, L"second") == STATUS_SUCCESS);
    HOST_CHECK(FirstStatus == STATUS_ACCESS_DENIED);
    HOST_CHECK_MSG(TakeTitle(L"second"), "a refused connection left the waiting one without its title");
    HOST_CHECK(TakeMarker());
    HOST_CHECK(IsListEmpty(&Server->Queue));
    Finish("first of two waiting connections refused");

    Start(FALSE);
    StartFirst();
    OnWait = RefuseFirstStartWindows;
    HOST_CHECK(Create(&Second, L"second") == STATUS_SUCCESS);
    HOST_CHECK(FirstStatus == STATUS_ACCESS_DENIED);
    HOST_CHECK_MSG(IsListEmpty(&Server->Queue), "a server of the Windows protocol got a title request");
    Finish("first of two waiting connections refused by a Windows server");

    Start(FALSE);
    StartFirst();
    OnWait = RefuseBoth;
    HOST_CHECK(Create(&Second, L"second") == STATUS_ACCESS_DENIED);
    HOST_CHECK(FirstStatus == STATUS_ACCESS_DENIED);
    Second.File.FsContext = NULL;
    OnWait = StartLegacy;
    HOST_CHECK(Create(&Second, L"third") == STATUS_SUCCESS);
    HOST_CHECK_MSG(TakeTitle(L"third"), "two refused connections kept the title from the next one");
    HOST_CHECK(TakeMarker());
    HOST_CHECK(IsListEmpty(&Server->Queue));
    Finish("both waiting connections refused");

    Start(FALSE);
    StartFirst();
    OnWait = RefuseSecond;
    HOST_CHECK(Create(&Second, L"second") == STATUS_ACCESS_DENIED);
    StartLegacy();
    ResumeFirst();
    HOST_CHECK(FirstStatus == STATUS_SUCCESS);
    HOST_CHECK_MSG(TakeTitle(L"first"), "a refused later connection took the first title away");
    HOST_CHECK(TakeMarker());
    HOST_CHECK(IsListEmpty(&Server->Queue));
    Finish("second of two waiting connections refused");

    Start(FALSE);
    StartFirst();
    OnWait = Disconnect;
    HOST_CHECK(Create(&Second, L"second") == STATUS_PIPE_DISCONNECTED);
    ResumeFirst();
    HOST_CHECK(FirstStatus == STATUS_PIPE_DISCONNECTED);
    Finish("server that goes away from two waiting connections");
}

int main(void)
{
    Start(TRUE);
    OnRelease = AttachSecond;
    HOST_CHECK(Create(&First, L"first") == STATUS_SUCCESS);
    HOST_CHECK(SecondStatus == STATUS_SUCCESS);
    HOST_CHECK_MSG(TakeTitle(L"first"), "a later connection's request is ahead of the first title");
    HOST_CHECK(TakeMarker());
    HOST_CHECK_MSG(IsListEmpty(&Server->Queue), "a second title was queued");
    Finish("legacy server");

    Start(FALSE);
    OnWait = StartLegacy;
    HOST_CHECK(Create(&First, L"first") == STATUS_SUCCESS);
    HOST_CHECK_MSG(TakeTitle(L"first"), "a request sent once the server became legacy is ahead of the first title");
    HOST_CHECK(TakeMarker());
    HOST_CHECK(IsListEmpty(&Server->Queue));
    Finish("server that becomes legacy");

    Start(FALSE);
    OnRelease = StartLegacy;
    HOST_CHECK_MSG(Create(&First, L"first") == STATUS_SUCCESS, "a connection failed because its server became legacy");
    HOST_CHECK_MSG(TakeTitle(L"first"), "a request sent once the server became legacy is ahead of the first title");
    HOST_CHECK(TakeMarker());
    HOST_CHECK(IsListEmpty(&Server->Queue));
    Finish("server that becomes legacy before the wait");

    Start(FALSE);
    OnWait = StartWindows;
    HOST_CHECK(Create(&First, L"first") == STATUS_SUCCESS);
    HOST_CHECK_MSG(IsListEmpty(&Server->Queue), "a server of the Windows protocol got a title request");
    Finish("server of the Windows protocol");

    Start(FALSE);
    OnWait = RefuseFirst;
    HOST_CHECK(Create(&First, L"first") == STATUS_ACCESS_DENIED);
    OnWait = StartLegacy;
    HOST_CHECK(Create(&Second, L"second") == STATUS_SUCCESS);
    HOST_CHECK_MSG(TakeTitle(L"second"), "a refused connection kept the title from the next one");
    HOST_CHECK(TakeMarker());
    HOST_CHECK(IsListEmpty(&Server->Queue));
    Finish("refused connection");

    Start(FALSE);
    OnRelease = StartLegacyFailRequest;
    HOST_CHECK_MSG(Create(&First, L"first") == STATUS_SUCCESS, "a connection to a legacy server needed a request");
    HostPoolFailAfter = -1;
    HOST_CHECK(TakeTitle(L"first"));
    HOST_CHECK(TakeMarker());
    HOST_CHECK(Create(&Second, L"second") == STATUS_SUCCESS);
    HOST_CHECK(IsListEmpty(&Server->Queue));
    Finish("no memory after the server became legacy");

    Start(FALSE);
    OnRelease = FailRequestStartLegacy;
    HOST_CHECK_MSG(Create(&First, L"first") == STATUS_SUCCESS, "a connection failed after its title was sent");
    HostPoolFailAfter = -1;
    HOST_CHECK(OnAcquire == NULL);
    HOST_CHECK(TakeTitle(L"first"));
    HOST_CHECK(TakeMarker());
    HOST_CHECK(IsListEmpty(&Server->Queue));
    Finish("no memory before the server became legacy");

    Start(FALSE);
    OnRelease = FailRequest;
    HOST_CHECK(Create(&First, L"first") == STATUS_NO_MEMORY);
    HostPoolFailAfter = -1;
    HOST_CHECK(IsListEmpty(&Server->Queue));
    OnWait = StartLegacy;
    HOST_CHECK(Create(&Second, L"second") == STATUS_SUCCESS);
    HOST_CHECK_MSG(TakeTitle(L"second"), "a failed connection kept the title from the next one");
    HOST_CHECK(TakeMarker());
    HOST_CHECK(IsListEmpty(&Server->Queue));
    Finish("no memory");

    Start(FALSE);
    OnWait = Disconnect;
    HOST_CHECK(Create(&First, L"first") == STATUS_PIPE_DISCONNECTED);
    Finish("server that goes away");

    TestTwoWaiting();
    TestEachAllocation(TRUE);
    TestEachAllocation(FALSE);
    TestUnneededTitle(FALSE);
    TestUnneededTitle(TRUE);
    TestFirstOnWindows();
    return HOST_CHECK_DONE();
}
